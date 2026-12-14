use anyhow::{anyhow, Context, Result};
use base64::{engine::general_purpose::STANDARD as B64, Engine};
use object::{Object, ObjectSection, ObjectSymbol, SectionKind};
use probe_rs::config::add_target_from_yaml;
use quick_xml::events::Event;
use quick_xml::Reader;
use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ImportedChipRecord {
    pub name: String,
    pub vendor: String,
    pub source: String,
    pub flash_start: u64,
    pub flash_size: u64,
    pub ram_start: u64,
    pub ram_size: u64,
    pub algorithms: Vec<String>,
    pub yaml_file: Option<String>,
}

#[derive(Debug, Clone)]
pub struct FlmSector {
    pub size: u32,
    pub addr: u32,
}

#[derive(Debug, Clone)]
pub struct ParsedFlm {
    pub dev_name: String,
    pub dev_addr: u32,
    pub dev_size: u32,
    pub page_size: u32,
    pub val_empty: u8,
    pub to_prog_ms: u32,
    pub to_erase_ms: u32,
    pub sectors: Vec<FlmSector>,
    pub instructions: Vec<u8>,
    pub data_section_offset: u64,
    pub pc_init: Option<u64>,
    pub pc_uninit: Option<u64>,
    pub pc_erase_all: Option<u64>,
    pub pc_erase_sector: u64,
    pub pc_program_page: u64,
    pub pc_verify: Option<u64>,
}

fn read_u32_le(buf: &[u8], off: usize) -> Result<u32> {
    let slice = buf
        .get(off..off + 4)
        .ok_or_else(|| anyhow!("FlashDevice truncated at u32 offset {off}"))?;
    Ok(u32::from_le_bytes([slice[0], slice[1], slice[2], slice[3]]))
}

/// Parse CMSIS-Pack FLM ELF binary into instructions, entry points, and FlashDevice geometry.
pub fn parse_flm_bytes(bytes: &[u8], fallback_name: &str) -> Result<ParsedFlm> {
    let obj = object::File::parse(bytes).context("Invalid ELF in .FLM")?;

    // Collect executable/data sections into contiguous image starting from lowest load addr.
    let mut sections_data: Vec<(u64, Vec<u8>, bool)> = Vec::new();
    for sec in obj.sections() {
        let kind = sec.kind();
        if matches!(
            kind,
            SectionKind::Text | SectionKind::ReadOnlyData | SectionKind::Data
        ) {
            if let Ok(data) = sec.data() {
                if !data.is_empty() {
                    let is_data = matches!(kind, SectionKind::Data);
                    sections_data.push((sec.address(), data.to_vec(), is_data));
                }
            }
        }
    }
    sections_data.sort_by_key(|(addr, _, _)| *addr);
    if sections_data.is_empty() {
        return Err(anyhow!("No loadable PrgCode/PrgData sections found in .FLM"));
    }

    let base_addr = sections_data[0].0;
    let mut end_addr = base_addr;
    let mut data_section_offset = 0u64;
    let mut found_data_sec = false;
    for (addr, data, is_data) in &sections_data {
        end_addr = end_addr.max(addr + data.len() as u64);
        if *is_data && !found_data_sec {
            data_section_offset = addr.saturating_sub(base_addr);
            found_data_sec = true;
        }
    }

    let total_len = usize::try_from(end_addr - base_addr)
        .map_err(|_| anyhow!("FLM section image size overflow"))?;
    if total_len == 0 || total_len > 1024 * 1024 {
        return Err(anyhow!("Unexpected FLM image size: {total_len} bytes"));
    }

    let mut image = vec![0u8; total_len];
    for (addr, data, _) in &sections_data {
        let off = (addr - base_addr) as usize;
        image[off..off + data.len()].copy_from_slice(data);
    }
    if !found_data_sec {
        data_section_offset = image.len() as u64;
    }

    let mut syms: HashMap<String, u64> = HashMap::new();
    for sym in obj.symbols() {
        if let Ok(name) = sym.name() {
            if !name.is_empty() && sym.address() >= base_addr {
                // Clear ARM Thumb bit (bit 0) for probe-rs raw PC offset, keep raw relative address.
                let rel = (sym.address() - base_addr) & !1u64;
                syms.insert(name.to_string(), rel);
            }
        }
    }

    // Locate FlashDevice descriptor bytes via symbol or FlashDev section.
    let flash_dev_bytes: Vec<u8> = if let Some(dev_sym) = obj
        .symbols()
        .find(|s| s.name().map(|n| n == "FlashDevice").unwrap_or(false))
    {
        let addr = dev_sym.address();
        let sec_idx = dev_sym
            .section_index()
            .ok_or_else(|| anyhow!("FlashDevice symbol has no section"))?;
        let sec = obj.section_by_index(sec_idx)?;
        let sec_data = sec.data()?;
        let off = usize::try_from(addr.saturating_sub(sec.address()))
            .map_err(|_| anyhow!("FlashDevice offset overflow"))?;
        sec_data
            .get(off..)
            .ok_or_else(|| anyhow!("FlashDevice symbol out of section bounds"))?
            .to_vec()
    } else if let Some(sec) = obj.section_by_name("DevDscr") {
        sec.data()?.to_vec()
    } else {
        let is_segger_ofl = syms.keys().any(|k| {
            k.starts_with("SEGGER_FL_") || k.contains("SEGGER_OFL")
        });
        if is_segger_ofl {
            return Err(anyhow!(
                "SEGGER proprietary Open Flashloader ABI (SEGGER_FL_*) is not CMSIS-FLM compatible; use a CMSIS-FLM/JLinkDevices XML+FLM pack or Keil .pack instead"
            ));
        }
        return Err(anyhow!("FlashDevice descriptor symbol/section missing in .FLM/.ELF"));
    };

    if flash_dev_bytes.len() < 168 {
        return Err(anyhow!(
            "FlashDevice struct too short ({} bytes < 168)",
            flash_dev_bytes.len()
        ));
    }

    // struct FlashDevice {
    //   u16 Vers (0..2); char DevName[128] (2..130); u16 DevType (130..132);
    //   u32 DevAdr (132..136); u32 szDev (136..140); u32 szPage (140..144);
    //   u32 Res (144..148); u8 valEmpty (148); u8 pad[3]; u32 toProg (152..156);
    //   u32 toErase (156..160); FlashSectors sectors[...] (160..);
    // }
    let raw_name = &flash_dev_bytes[2..130];
    let nul_pos = raw_name.iter().position(|&b| b == 0).unwrap_or(raw_name.len());
    let mut dev_name = String::from_utf8_lossy(&raw_name[..nul_pos])
        .trim()
        .to_string();
    if dev_name.is_empty() {
        dev_name = fallback_name.to_string();
    }

    let dev_addr = read_u32_le(&flash_dev_bytes, 132)?;
    let dev_size = read_u32_le(&flash_dev_bytes, 136)?;
    let page_size = read_u32_le(&flash_dev_bytes, 140)?;
    let val_empty = flash_dev_bytes[148];
    let to_prog_ms = read_u32_le(&flash_dev_bytes, 152)?;
    let to_erase_ms = read_u32_le(&flash_dev_bytes, 156)?;

    let mut sectors = Vec::new();
    let mut off = 160usize;
    while off + 8 <= flash_dev_bytes.len() {
        let sz = read_u32_le(&flash_dev_bytes, off)?;
        let addr = read_u32_le(&flash_dev_bytes, off + 4)?;
        if sz == 0xFFFF_FFFF && addr == 0xFFFF_FFFF {
            break;
        }
        if sz > 0 {
            sectors.push(FlmSector { size: sz, addr });
        }
        off += 8;
    }
    if sectors.is_empty() {
        sectors.push(FlmSector {
            size: page_size.max(1024),
            addr: 0,
        });
    }

    let pc_erase_sector = syms
        .get("EraseSector")
        .copied()
        .ok_or_else(|| anyhow!("Required symbol EraseSector missing in .FLM"))?;
    let pc_program_page = syms
        .get("ProgramPage")
        .copied()
        .ok_or_else(|| anyhow!("Required symbol ProgramPage missing in .FLM"))?;

    Ok(ParsedFlm {
        dev_name,
        dev_addr,
        dev_size,
        page_size: page_size.max(1),
        val_empty,
        to_prog_ms: to_prog_ms.max(100),
        to_erase_ms: to_erase_ms.max(500),
        sectors,
        instructions: image,
        data_section_offset,
        pc_init: syms.get("Init").copied(),
        pc_uninit: syms.get("UnInit").copied(),
        pc_erase_all: syms.get("EraseChip").copied(),
        pc_erase_sector,
        pc_program_page,
        pc_verify: syms.get("Verify").copied(),
    })
}

fn sanitize_name(raw: &str) -> String {
    raw.chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '_' || c == '-' {
                c
            } else {
                '_'
            }
        })
        .collect()
}

/// Build a probe-rs compatible YAML target family string supporting multiple Flash banks/algorithms.
pub fn build_probe_rs_family_yaml_multi(
    family_name: &str,
    _vendor: &str,
    chip_name: &str,
    flms: &[(ParsedFlm, bool)],
    ram_start: u64,
    ram_size: u64,
    core_type: &str,
) -> String {
    let resolved_core = if core_type.trim().is_empty() {
        "armv7m"
    } else {
        core_type.trim()
    };
    let effective_ram_size = if ram_size == 0 { 0x8000 } else { ram_size };

    let mut used_names = std::collections::HashSet::new();
    let mut unique_names = Vec::with_capacity(flms.len());
    for (flm, _) in flms {
        let base_raw = sanitize_name(if flm.dev_name.is_empty() {
            chip_name
        } else {
            &flm.dev_name
        })
        .to_lowercase();
        let base = if base_raw.is_empty() {
            "flash".to_string()
        } else {
            base_raw
        };
        let mut cand = base.clone();
        let mut suffix = 2usize;
        while !used_names.insert(cand.clone()) {
            cand = format!("{base}_{suffix}");
            suffix += 1;
        }
        unique_names.push(cand);
    }

    // Prioritize want_default == true entries; only one default algorithm/Nvm region may cover any address span.
    let mut order: Vec<usize> = (0..flms.len()).collect();
    order.sort_by_key(|&i| if flms[i].1 { 0usize } else { 1usize });

    let mut nvm_ranges: Vec<(u64, u64)> = Vec::new();
    let mut final_defaults = vec![false; flms.len()];
    for idx in order {
        let (flm, _) = &flms[idx];
        let start = flm.dev_addr as u64;
        let size = flm.dev_size as u64;
        if size == 0 {
            continue;
        }
        let end = start.saturating_add(size);
        let overlaps = nvm_ranges
            .iter()
            .any(|&(rs, re)| start < re && rs < end);
        if !overlaps {
            nvm_ranges.push((start, end));
            final_defaults[idx] = true;
        }
    }
    nvm_ranges.sort_by_key(|&(start, _)| start);

    let mut out = String::new();
    out.push_str(&format!("name: \"{}\"\n", family_name.replace('"', "")));
    out.push_str("variants:\n");
    out.push_str(&format!("  - name: \"{}\"\n", chip_name.replace('"', "")));
    out.push_str("    cores:\n");
    out.push_str("      - name: main\n");
    out.push_str(&format!("        type: {}\n", resolved_core));
    out.push_str("        core_access_options: !Arm\n");
    out.push_str("          ap: !v1 0\n");
    out.push_str("    memory_map:\n");
    for &(start, end) in &nvm_ranges {
        out.push_str("      - !Nvm\n");
        out.push_str(&format!(
            "        range:\n          start: {:#x}\n          end: {:#x}\n",
            start, end
        ));
        out.push_str("        cores:\n          - main\n");
    }
    out.push_str("      - !Ram\n");
    out.push_str(&format!(
        "        range:\n          start: {:#x}\n          end: {:#x}\n",
        ram_start,
        ram_start + effective_ram_size
    ));
    out.push_str("        cores:\n          - main\n");
    out.push_str("    flash_algorithms:\n");
    for algo_name in &unique_names {
        out.push_str(&format!("      - {}\n", algo_name));
    }
    out.push_str("flash_algorithms:\n");
    for ((flm, _), (algo_name, &is_default)) in flms
        .iter()
        .zip(unique_names.iter().zip(final_defaults.iter()))
    {
        out.push_str(&format!("  - name: {}\n", algo_name));
        out.push_str(&format!(
            "    description: \"{}\"\n",
            flm.dev_name.replace('"', "")
        ));
        out.push_str(&format!(
            "    default: {}\n",
            if is_default { "true" } else { "false" }
        ));
        out.push_str(&format!(
            "    instructions: {}\n",
            B64.encode(&flm.instructions)
        ));
        if let Some(v) = flm.pc_init {
            out.push_str(&format!("    pc_init: {:#x}\n", v));
        }
        if let Some(v) = flm.pc_uninit {
            out.push_str(&format!("    pc_uninit: {:#x}\n", v));
        }
        if let Some(v) = flm.pc_erase_all {
            out.push_str(&format!("    pc_erase_all: {:#x}\n", v));
        }
        out.push_str(&format!("    pc_erase_sector: {:#x}\n", flm.pc_erase_sector));
        out.push_str(&format!("    pc_program_page: {:#x}\n", flm.pc_program_page));
        if let Some(v) = flm.pc_verify {
            out.push_str(&format!("    pc_verify: {:#x}\n", v));
        }
        out.push_str(&format!(
            "    data_section_offset: {:#x}\n",
            flm.data_section_offset
        ));
        out.push_str("    cores:\n      - main\n");
        out.push_str("    flash_properties:\n");
        out.push_str(&format!(
            "      address_range:\n        start: {:#x}\n        end: {:#x}\n",
            flm.dev_addr as u64,
            flm.dev_addr as u64 + flm.dev_size as u64
        ));
        out.push_str(&format!("      page_size: {:#x}\n", flm.page_size));
        out.push_str(&format!("      erased_byte_value: {:#x}\n", flm.val_empty));
        out.push_str(&format!(
            "      program_page_timeout: {}\n",
            flm.to_prog_ms
        ));
        out.push_str(&format!(
            "      erase_sector_timeout: {}\n",
            flm.to_erase_ms
        ));
        out.push_str("      sectors:\n");
        for sec in &flm.sectors {
            out.push_str(&format!("        - size: {:#x}\n", sec.size));
            out.push_str(&format!("          address: {:#x}\n", sec.addr));
        }
    }
    out
}

/// Build a probe-rs compatible YAML target family string from parsed FLM and memory bounds.
pub fn build_probe_rs_family_yaml(
    family_name: &str,
    vendor: &str,
    chip_name: &str,
    flm: &ParsedFlm,
    ram_start: u64,
    ram_size: u64,
    core_type: &str,
) -> String {
    build_probe_rs_family_yaml_multi(
        family_name,
        vendor,
        chip_name,
        &[(flm.clone(), true)],
        ram_start,
        ram_size,
        core_type,
    )
}

fn summarize_nvm_bounds(flms: &[(ParsedFlm, bool)]) -> (u64, u64) {
    let mut order: Vec<usize> = (0..flms.len()).collect();
    order.sort_by_key(|&i| if flms[i].1 { 0usize } else { 1usize });

    let mut nvm_ranges: Vec<(u64, u64)> = Vec::new();
    for idx in order {
        let (flm, _) = &flms[idx];
        let start = flm.dev_addr as u64;
        let size = flm.dev_size as u64;
        if size == 0 {
            continue;
        }
        let end = start.saturating_add(size);
        let overlaps = nvm_ranges
            .iter()
            .any(|&(rs, re)| start < re && rs < end);
        if !overlaps {
            nvm_ranges.push((start, end));
        }
    }
    nvm_ranges.sort_by_key(|&(start, _)| start);
    let flash_start = nvm_ranges.first().map(|&(s, _)| s).unwrap_or(0);
    let flash_size: u64 = nvm_ranges.iter().map(|&(s, e)| e - s).sum();
    (flash_start, flash_size)
}

fn targets_dir(storage_dir: &Path) -> PathBuf {
    storage_dir.join("targets")
}

fn index_path(storage_dir: &Path) -> PathBuf {
    storage_dir.join("custom_targets.json")
}

pub fn load_persisted_records(storage_dir: &Path) -> Vec<ImportedChipRecord> {
    let p = index_path(storage_dir);
    if let Ok(raw) = fs::read_to_string(p) {
        if let Ok(list) = serde_json::from_str::<Vec<ImportedChipRecord>>(&raw) {
            return list;
        }
    }
    Vec::new()
}

pub fn save_persisted_records(storage_dir: &Path, records: &[ImportedChipRecord]) -> Result<()> {
    fs::create_dir_all(storage_dir)?;
    let json = serde_json::to_string_pretty(records)?;
    fs::write(index_path(storage_dir), json)?;
    Ok(())
}

pub fn load_persisted_targets(storage_dir: &Path) -> usize {
    let mut loaded = 0usize;
    let dir = targets_dir(storage_dir);
    if let Ok(entries) = fs::read_dir(dir) {
        for entry in entries.flatten() {
            let path = entry.path();
            if path.extension().and_then(|e| e.to_str()) == Some("yaml") {
                if let Ok(yaml) = fs::read_to_string(&path) {
                    if add_target_from_yaml(yaml.as_bytes()).is_ok() {
                        loaded += 1;
                    }
                }
            }
        }
    }
    loaded
}

fn persist_yaml_record(
    storage_dir: &Path,
    record: ImportedChipRecord,
    yaml_opt: Option<(&str, &str)>,
) -> Result<ImportedChipRecord> {
    fs::create_dir_all(targets_dir(storage_dir))?;
    let mut stored = record.clone();

    if let Some((yaml_file_name, yaml_content)) = yaml_opt {
        add_target_from_yaml(yaml_content.as_bytes())
            .map_err(|e| anyhow!("probe-rs YAML validation failed: {e}"))?;
        let yaml_path = targets_dir(storage_dir).join(yaml_file_name);
        fs::write(&yaml_path, yaml_content)?;
        stored.yaml_file = Some(yaml_file_name.to_string());
    }

    let mut existing = load_persisted_records(storage_dir);
    existing.retain(|r| !r.name.eq_ignore_ascii_case(&stored.name));
    existing.push(stored.clone());
    save_persisted_records(storage_dir, &existing)?;
    Ok(stored)
}

#[derive(Debug, Clone)]
pub struct PdscAlgorithm {
    pub path: String,
    pub start: Option<u64>,
    pub size: Option<u64>,
    pub is_default: bool,
}

#[derive(Debug, Clone)]
pub struct PdscDevice {
    pub name: String,
    pub vendor: String,
    pub ram_start: u64,
    pub ram_size: u64,
    pub core_type: String,
    pub algos: Vec<PdscAlgorithm>,
}

fn parse_u64_radix(s: &str) -> Option<u64> {
    let trimmed = s.trim();
    if let Some(hex) = trimmed
        .strip_prefix("0x")
        .or_else(|| trimmed.strip_prefix("0X"))
    {
        u64::from_str_radix(hex, 16).ok()
    } else {
        trimmed.parse::<u64>().ok()
    }
}

fn parse_pdsc_algorithm(e: &quick_xml::events::BytesStart) -> Option<PdscAlgorithm> {
    let mut path = String::new();
    let mut start = None;
    let mut size = None;
    let mut is_default = true;
    for attr in e.attributes().flatten() {
        let key = attr.key.as_ref();
        let val = String::from_utf8_lossy(&attr.value).trim().to_string();
        match key {
            b"name" => path = val.replace('\\', "/"),
            b"start" => start = parse_u64_radix(&val),
            b"size" => size = parse_u64_radix(&val),
            b"default" => {
                is_default = !(val == "0" || val.eq_ignore_ascii_case("false"));
            }
            _ => {}
        }
    }
    if path.is_empty() {
        None
    } else {
        Some(PdscAlgorithm {
            path,
            start,
            size,
            is_default,
        })
    }
}

fn push_pdsc_algo(list: &mut Vec<PdscAlgorithm>, algo: PdscAlgorithm) {
    let key = algo.path.to_ascii_lowercase();
    if let Some(pos) = list.iter().position(|a| a.path.to_ascii_lowercase() == key) {
        list[pos] = algo;
    } else {
        list.push(algo);
    }
}

pub fn parse_pdsc_devices(xml: &str) -> Vec<PdscDevice> {
    let mut reader = Reader::from_str(xml);
    reader.config_mut().trim_text(true);

    let mut vendor = String::from("Keil Pack");
    let mut family_name = String::new();
    let mut sub_family_name = String::new();
    let mut in_sub_family = false;

    let mut family_ram: Option<(u64, u64)> = None;
    let mut sub_ram: Option<(u64, u64)> = None;
    let mut dev_ram: Option<(u64, u64)> = None;

    let mut family_core: Option<String> = None;
    let mut sub_core: Option<String> = None;
    let mut dev_core: Option<String> = None;

    let mut family_algos: Vec<PdscAlgorithm> = Vec::new();
    let mut sub_algos: Vec<PdscAlgorithm> = Vec::new();
    let mut dev_algos: Vec<PdscAlgorithm> = Vec::new();

    let mut cur_device_name: Option<String> = None;
    let mut devices = Vec::new();
    let mut buf = Vec::new();
    let mut in_vendor = false;

    let handle_memory = |e: &quick_xml::events::BytesStart,
                         cur_dev: &Option<String>,
                         in_sub: bool,
                         fam_r: &mut Option<(u64, u64)>,
                         sub_r: &mut Option<(u64, u64)>,
                         dev_r: &mut Option<(u64, u64)>| {
        let mut id = String::new();
        let mut start = 0u64;
        let mut size = 0u64;
        for attr in e.attributes().flatten() {
            match attr.key.as_ref() {
                b"id" | b"name" => {
                    id = String::from_utf8_lossy(&attr.value).to_string();
                }
                b"start" => start = parse_u64_radix(&String::from_utf8_lossy(&attr.value)).unwrap_or(0),
                b"size" => size = parse_u64_radix(&String::from_utf8_lossy(&attr.value)).unwrap_or(0),
                _ => {}
            }
        }
        if id.to_ascii_uppercase().contains("IRAM") && size > 0 {
            let slot = if cur_dev.is_some() {
                dev_r
            } else if in_sub {
                sub_r
            } else {
                fam_r
            };
            if slot.map(|(_, s)| size > s).unwrap_or(true) {
                *slot = Some((start, size));
            }
        }
    };

    let handle_processor = |e: &quick_xml::events::BytesStart,
                            cur_dev: &Option<String>,
                            in_sub: bool,
                            fam_c: &mut Option<String>,
                            sub_c: &mut Option<String>,
                            dev_c: &mut Option<String>| {
        for attr in e.attributes().flatten() {
            if attr.key.as_ref() == b"Dcore" {
                let raw = String::from_utf8_lossy(&attr.value).trim().to_string();
                if !raw.is_empty() {
                    let mapped = map_jlink_core_to_probe_rs(&raw).to_string();
                    if cur_dev.is_some() {
                        *dev_c = Some(mapped);
                    } else if in_sub {
                        *sub_c = Some(mapped);
                    } else {
                        *fam_c = Some(mapped);
                    }
                }
            }
        }
    };

    let handle_algorithm = |e: &quick_xml::events::BytesStart,
                            cur_dev: &Option<String>,
                            in_sub: bool,
                            fam_a: &mut Vec<PdscAlgorithm>,
                            sub_a: &mut Vec<PdscAlgorithm>,
                            dev_a: &mut Vec<PdscAlgorithm>| {
        if let Some(algo) = parse_pdsc_algorithm(e) {
            if cur_dev.is_some() {
                push_pdsc_algo(dev_a, algo);
            } else if in_sub {
                push_pdsc_algo(sub_a, algo);
            } else {
                push_pdsc_algo(fam_a, algo);
            }
        }
    };

    loop {
        match reader.read_event_into(&mut buf) {
            Ok(Event::Start(e)) => {
                let tag = String::from_utf8_lossy(e.name().as_ref()).to_string();
                match tag.as_str() {
                    "vendor" => in_vendor = true,
                    "family" => {
                        for attr in e.attributes().flatten() {
                            if attr.key.as_ref() == b"Dfamily" {
                                family_name = String::from_utf8_lossy(&attr.value).to_string();
                            } else if attr.key.as_ref() == b"Dvendor" {
                                let dv = String::from_utf8_lossy(&attr.value).to_string();
                                vendor = dv.split(':').next().unwrap_or(&dv).to_string();
                            }
                        }
                    }
                    "subFamily" => {
                        in_sub_family = true;
                        sub_ram = None;
                        sub_core = None;
                        sub_algos.clear();
                        sub_family_name.clear();
                        for attr in e.attributes().flatten() {
                            if attr.key.as_ref() == b"DsubFamily" {
                                sub_family_name = String::from_utf8_lossy(&attr.value).to_string();
                            }
                        }
                    }
                    "device" => {
                        let mut dev_name = if !sub_family_name.is_empty() {
                            sub_family_name.clone()
                        } else {
                            family_name.clone()
                        };
                        for attr in e.attributes().flatten() {
                            if attr.key.as_ref() == b"Dname" {
                                dev_name = String::from_utf8_lossy(&attr.value).to_string();
                            }
                        }
                        cur_device_name = Some(dev_name);
                        dev_ram = None;
                        dev_core = None;
                        dev_algos.clear();
                    }
                    "memory" => handle_memory(
                        &e,
                        &cur_device_name,
                        in_sub_family,
                        &mut family_ram,
                        &mut sub_ram,
                        &mut dev_ram,
                    ),
                    "processor" => handle_processor(
                        &e,
                        &cur_device_name,
                        in_sub_family,
                        &mut family_core,
                        &mut sub_core,
                        &mut dev_core,
                    ),
                    "algorithm" => handle_algorithm(
                        &e,
                        &cur_device_name,
                        in_sub_family,
                        &mut family_algos,
                        &mut sub_algos,
                        &mut dev_algos,
                    ),
                    _ => {}
                }
            }
            Ok(Event::Empty(e)) => {
                let tag = String::from_utf8_lossy(e.name().as_ref()).to_string();
                match tag.as_str() {
                    "device" => {
                        let mut dev_name = if !sub_family_name.is_empty() {
                            sub_family_name.clone()
                        } else {
                            family_name.clone()
                        };
                        for attr in e.attributes().flatten() {
                            if attr.key.as_ref() == b"Dname" {
                                dev_name = String::from_utf8_lossy(&attr.value).to_string();
                            }
                        }
                        if !dev_name.is_empty() {
                            let (ram_start, ram_size) = sub_ram
                                .or(family_ram)
                                .unwrap_or((0x2000_0000u64, 0x8000u64));
                            let core_type = sub_core
                                .clone()
                                .or_else(|| family_core.clone())
                                .unwrap_or_else(|| "armv7m".to_string());
                            let mut merged_algos = Vec::new();
                            for a in &family_algos {
                                push_pdsc_algo(&mut merged_algos, a.clone());
                            }
                            for a in &sub_algos {
                                push_pdsc_algo(&mut merged_algos, a.clone());
                            }
                            devices.push(PdscDevice {
                                name: dev_name,
                                vendor: vendor.clone(),
                                ram_start,
                                ram_size,
                                core_type,
                                algos: merged_algos,
                            });
                        }
                    }
                    "memory" => handle_memory(
                        &e,
                        &cur_device_name,
                        in_sub_family,
                        &mut family_ram,
                        &mut sub_ram,
                        &mut dev_ram,
                    ),
                    "processor" => handle_processor(
                        &e,
                        &cur_device_name,
                        in_sub_family,
                        &mut family_core,
                        &mut sub_core,
                        &mut dev_core,
                    ),
                    "algorithm" => handle_algorithm(
                        &e,
                        &cur_device_name,
                        in_sub_family,
                        &mut family_algos,
                        &mut sub_algos,
                        &mut dev_algos,
                    ),
                    _ => {}
                }
            }
            Ok(Event::Text(t)) => {
                if in_vendor {
                    if let Ok(txt) = t.unescape() {
                        let clean = txt.trim();
                        if !clean.is_empty() {
                            vendor = clean.to_string();
                        }
                    }
                }
            }
            Ok(Event::End(e)) => {
                let tag = e.name();
                if tag.as_ref() == b"vendor" {
                    in_vendor = false;
                } else if tag.as_ref() == b"device" {
                    if let Some(dev_name) = cur_device_name.take() {
                        if !dev_name.is_empty() {
                            let (ram_start, ram_size) = dev_ram
                                .or(sub_ram)
                                .or(family_ram)
                                .unwrap_or((0x2000_0000u64, 0x8000u64));
                            let core_type = dev_core
                                .take()
                                .or_else(|| sub_core.clone())
                                .or_else(|| family_core.clone())
                                .unwrap_or_else(|| "armv7m".to_string());
                            let mut merged_algos = Vec::new();
                            for a in &family_algos {
                                push_pdsc_algo(&mut merged_algos, a.clone());
                            }
                            for a in &sub_algos {
                                push_pdsc_algo(&mut merged_algos, a.clone());
                            }
                            for a in dev_algos.drain(..) {
                                push_pdsc_algo(&mut merged_algos, a);
                            }
                            devices.push(PdscDevice {
                                name: dev_name,
                                vendor: vendor.clone(),
                                ram_start,
                                ram_size,
                                core_type,
                                algos: merged_algos,
                            });
                        }
                    }
                    dev_ram = None;
                    dev_core = None;
                    dev_algos.clear();
                } else if tag.as_ref() == b"subFamily" {
                    in_sub_family = false;
                    sub_family_name.clear();
                    sub_ram = None;
                    sub_core = None;
                    sub_algos.clear();
                } else if tag.as_ref() == b"family" {
                    family_name.clear();
                    family_ram = None;
                    family_core = None;
                    family_algos.clear();
                    in_sub_family = false;
                    sub_family_name.clear();
                    sub_ram = None;
                    sub_core = None;
                    sub_algos.clear();
                }
            }
            Ok(Event::Eof) => break,
            Err(_) => break,
            _ => {}
        }
        buf.clear();
    }

    devices
}

pub fn import_keil_file(
    file_path: &Path,
    storage_dir: &Path,
) -> Result<Vec<ImportedChipRecord>> {
    let ext = file_path
        .extension()
        .and_then(|e| e.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();

    if ext == "flm" {
        let bytes = fs::read(file_path).with_context(|| format!("Read {:?}", file_path))?;
        let stem = file_path
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("CustomFLM");
        let parsed = parse_flm_bytes(&bytes, stem)?;
        let chip_name = sanitize_name(&parsed.dev_name);
        let family_name = format!("Keil_{}", chip_name);
        let yaml = build_probe_rs_family_yaml(
            &family_name,
            "Keil FLM",
            &chip_name,
            &parsed,
            0x2000_0000,
            0x8000,
            "armv7m",
        );
        let yaml_file = format!("{}.yaml", chip_name);
        let rec = ImportedChipRecord {
            name: chip_name.clone(),
            vendor: "Keil FLM".to_string(),
            source: format!("Keil .FLM ({})", file_path.file_name().unwrap_or_default().to_string_lossy()),
            flash_start: parsed.dev_addr as u64,
            flash_size: parsed.dev_size as u64,
            ram_start: 0x2000_0000,
            ram_size: 0x8000,
            algorithms: vec![parsed.dev_name],
            yaml_file: Some(yaml_file.clone()),
        };
        let saved = persist_yaml_record(storage_dir, rec, Some((&yaml_file, &yaml)))?;
        return Ok(vec![saved]);
    }

    if ext == "pack" {
        let f = fs::File::open(file_path).with_context(|| format!("Open {:?}", file_path))?;
        let mut archive = zip::ZipArchive::new(f).context("Invalid .pack ZIP archive")?;

        let mut pdsc_xml = None;
        let mut flm_map: HashMap<String, Vec<u8>> = HashMap::new();
        for i in 0..archive.len() {
            let mut entry = archive.by_index(i)?;
            let name = entry.name().replace('\\', "/");
            if name.to_ascii_lowercase().ends_with(".pdsc") && pdsc_xml.is_none() {
                let mut s = String::new();
                entry.read_to_string(&mut s)?;
                pdsc_xml = Some(s);
            } else if name.to_ascii_lowercase().ends_with(".flm") {
                let mut buf = Vec::new();
                entry.read_to_end(&mut buf)?;
                flm_map.insert(name.to_ascii_lowercase(), buf);
            }
        }

        let devices = pdsc_xml
            .as_deref()
            .map(parse_pdsc_devices)
            .unwrap_or_default();
        let mut imported = Vec::new();

        for dev in devices {
            let mut parsed_algos: Vec<(ParsedFlm, bool)> = Vec::new();
            let mut loaded_algo_paths: Vec<String> = Vec::new();
            for algo in &dev.algos {
                let key = algo.path.trim_start_matches('/').to_ascii_lowercase();
                let found = flm_map.get(&key).or_else(|| {
                    let base = Path::new(&key)
                        .file_name()
                        .and_then(|s| s.to_str())
                        .unwrap_or("")
                        .to_ascii_lowercase();
                    flm_map.iter().find_map(|(k, v)| {
                        if k.ends_with(&format!("/{base}")) || k == &base {
                            Some(v)
                        } else {
                            None
                        }
                    })
                });
                if let Some(flm_bytes) = found {
                    if let Ok(mut parsed) = parse_flm_bytes(flm_bytes, &dev.name) {
                        if let Some(start) = algo.start {
                            if let Ok(start32) = u32::try_from(start) {
                                parsed.dev_addr = start32;
                            }
                        }
                        if let Some(sz) = algo.size {
                            if sz > 0 {
                                if let Ok(sz32) = u32::try_from(sz) {
                                    parsed.dev_size = sz32;
                                }
                            }
                        }
                        parsed_algos.push((parsed, algo.is_default));
                        loaded_algo_paths.push(algo.path.clone());
                    }
                }
            }
            if !parsed_algos.is_empty() {
                let safe = sanitize_name(&dev.name);
                let yaml = build_probe_rs_family_yaml_multi(
                    &format!("Pack_{}", safe),
                    &dev.vendor,
                    &dev.name,
                    &parsed_algos,
                    dev.ram_start,
                    dev.ram_size,
                    &dev.core_type,
                );
                let (flash_start, flash_size) = summarize_nvm_bounds(&parsed_algos);
                let yaml_file = format!("{}.yaml", safe);
                let rec = ImportedChipRecord {
                    name: dev.name.clone(),
                    vendor: dev.vendor.clone(),
                    source: format!(
                        "Keil .pack ({})",
                        file_path.file_name().unwrap_or_default().to_string_lossy()
                    ),
                    flash_start,
                    flash_size,
                    ram_start: dev.ram_start,
                    ram_size: dev.ram_size,
                    algorithms: loaded_algo_paths,
                    yaml_file: Some(yaml_file.clone()),
                };
                if let Ok(saved) =
                    persist_yaml_record(storage_dir, rec, Some((&yaml_file, &yaml)))
                {
                    imported.push(saved);
                }
            }
        }

        // Fallback: if PDSC had no direct algorithm matches, import embedded FLMs directly.
        if imported.is_empty() {
            for (path_key, flm_bytes) in flm_map {
                let stem = Path::new(&path_key)
                    .file_stem()
                    .and_then(|s| s.to_str())
                    .unwrap_or("PackFLM");
                if let Ok(parsed) = parse_flm_bytes(&flm_bytes, stem) {
                    let chip_name = sanitize_name(&parsed.dev_name);
                    let yaml = build_probe_rs_family_yaml(
                        &format!("Pack_{}", chip_name),
                        "Keil Pack",
                        &chip_name,
                        &parsed,
                        0x2000_0000,
                        0x8000,
                        "armv7m",
                    );
                    let yaml_file = format!("{}.yaml", chip_name);
                    let rec = ImportedChipRecord {
                        name: chip_name.clone(),
                        vendor: "Keil Pack".to_string(),
                        source: format!("Keil .pack ({})", path_key),
                        flash_start: parsed.dev_addr as u64,
                        flash_size: parsed.dev_size as u64,
                        ram_start: 0x2000_0000,
                        ram_size: 0x8000,
                        algorithms: vec![parsed.dev_name],
                        yaml_file: Some(yaml_file.clone()),
                    };
                    if let Ok(saved) =
                        persist_yaml_record(storage_dir, rec, Some((&yaml_file, &yaml)))
                    {
                        imported.push(saved);
                    }
                }
            }
        }

        if imported.is_empty() {
            return Err(anyhow!("No valid .FLM algorithms found inside .pack archive"));
        }
        return Ok(imported);
    }

    Err(anyhow!("Unsupported Keil algorithm extension: .{ext}"))
}

#[derive(Debug, Default)]
pub struct IarFlashDesc {
    pub exe_path: String,
    pub flash_base: u64,
    pub page_size: u32,
    pub block_info: String,
}

pub fn parse_iar_board_xml(xml: &str) -> Vec<(String, String)> {
    let mut reader = Reader::from_str(xml);
    reader.config_mut().trim_text(true);
    let mut out = Vec::new();
    let mut cur_tag = String::new();
    let mut cur_range = String::new();
    let mut cur_loader = String::new();
    let mut buf = Vec::new();

    loop {
        match reader.read_event_into(&mut buf) {
            Ok(Event::Start(e)) => {
                cur_tag = String::from_utf8_lossy(e.name().as_ref()).to_string();
                if cur_tag == "pass" {
                    cur_range.clear();
                    cur_loader.clear();
                }
            }
            Ok(Event::Text(t)) => {
                if let Ok(txt) = t.unescape() {
                    let v = txt.trim().to_string();
                    if cur_tag == "range" {
                        cur_range = v;
                    } else if cur_tag == "loader" {
                        cur_loader = v;
                    }
                }
            }
            Ok(Event::End(e)) => {
                if e.name().as_ref() == b"pass" && !cur_loader.is_empty() {
                    out.push((cur_range.clone(), cur_loader.clone()));
                }
                cur_tag.clear();
            }
            Ok(Event::Eof) => break,
            Err(_) => break,
            _ => {}
        }
        buf.clear();
    }
    out
}

pub fn parse_iar_flash_xml(xml: &str) -> IarFlashDesc {
    let mut reader = Reader::from_str(xml);
    reader.config_mut().trim_text(true);
    let mut desc = IarFlashDesc {
        flash_base: 0x0800_0000,
        page_size: 256,
        ..Default::default()
    };
    let mut cur_tag = String::new();
    let mut buf = Vec::new();

    loop {
        match reader.read_event_into(&mut buf) {
            Ok(Event::Start(e)) => {
                cur_tag = String::from_utf8_lossy(e.name().as_ref()).to_string();
            }
            Ok(Event::Text(t)) => {
                if let Ok(txt) = t.unescape() {
                    let v = txt.trim();
                    match cur_tag.as_str() {
                        "exe" => desc.exe_path = v.to_string(),
                        "page" => {
                            if let Some(p) = parse_u64_radix(v) {
                                desc.page_size = p as u32;
                            }
                        }
                        "flash_base" => {
                            if let Some(b) = parse_u64_radix(v) {
                                desc.flash_base = b;
                            }
                        }
                        "block" => desc.block_info = v.to_string(),
                        _ => {}
                    }
                }
            }
            Ok(Event::End(_)) => cur_tag.clear(),
            Ok(Event::Eof) => break,
            Err(_) => break,
            _ => {}
        }
        buf.clear();
    }
    desc
}

pub fn import_iar_file(
    file_path: &Path,
    storage_dir: &Path,
) -> Result<Vec<ImportedChipRecord>> {
    let ext = file_path
        .extension()
        .and_then(|e| e.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    let stem = file_path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("IAR_Target");

    let mut flash_start = 0x0800_0000u64;
    let mut flash_size = 0x20000u64;
    let mut page_size = 256u32;
    let mut algos = Vec::new();
    let mut out_elf_path: Option<PathBuf> = None;

    if ext == "board" {
        let xml = fs::read_to_string(file_path)?;
        let passes = parse_iar_board_xml(&xml);
        if passes.is_empty() {
            return Err(anyhow!("No <pass>/<loader> entries in IAR .board file"));
        }
        for (range, loader) in passes {
            algos.push(format!("{loader} [{range}]"));
        }
    } else if ext == "flash" {
        let xml = fs::read_to_string(file_path)?;
        let desc = parse_iar_flash_xml(&xml);
        flash_start = desc.flash_base;
        page_size = desc.page_size.max(64);
        algos.push(if desc.exe_path.is_empty() {
            file_path.file_name().unwrap_or_default().to_string_lossy().to_string()
        } else {
            desc.exe_path.clone()
        });
        if !desc.exe_path.is_empty() {
            let candidate = file_path.parent().unwrap_or(Path::new(".")).join(&desc.exe_path);
            if candidate.exists() {
                out_elf_path = Some(candidate);
            }
        }
    } else if ext == "out" {
        out_elf_path = Some(file_path.to_path_buf());
        algos.push(file_path.file_name().unwrap_or_default().to_string_lossy().to_string());
    } else {
        return Err(anyhow!("Unsupported IAR file extension: .{ext}"));
    }

    // Attempt ELF extraction if an IAR .out loader binary was provided or resolved.
    let mut yaml_payload: Option<(String, String)> = None;
    if let Some(elf_path) = out_elf_path {
        let elf_bytes = fs::read(&elf_path)?;
        let obj = object::File::parse(&*elf_bytes).context("Invalid IAR .out ELF")?;
        let mut syms: HashMap<String, u64> = HashMap::new();
        let mut code_bytes = Vec::new();
        let mut base_addr = u64::MAX;
        for sec in obj.sections() {
            if matches!(sec.kind(), SectionKind::Text | SectionKind::ReadOnlyData | SectionKind::Data) {
                if let Ok(d) = sec.data() {
                    if !d.is_empty() {
                        base_addr = base_addr.min(sec.address());
                        code_bytes.extend_from_slice(d);
                    }
                }
            }
        }
        for sym in obj.symbols() {
            if let Ok(name) = sym.name() {
                if base_addr != u64::MAX && sym.address() >= base_addr {
                    syms.insert(name.to_string(), (sym.address() - base_addr) & !1u64);
                }
            }
        }
        if !code_bytes.is_empty() && syms.contains_key("FlashWrite") && syms.contains_key("FlashErase") {
            let parsed = ParsedFlm {
                dev_name: stem.to_string(),
                dev_addr: flash_start as u32,
                dev_size: flash_size as u32,
                page_size,
                val_empty: 0xFF,
                to_prog_ms: 200,
                to_erase_ms: 2000,
                sectors: vec![FlmSector {
                    size: 2048,
                    addr: 0,
                }],
                instructions: code_bytes.clone(),
                data_section_offset: code_bytes.len() as u64,
                pc_init: syms.get("FlashInit").copied(),
                pc_uninit: syms.get("FlashSignoff").copied(),
                pc_erase_all: None,
                pc_erase_sector: syms["FlashErase"],
                pc_program_page: syms["FlashWrite"],
                pc_verify: None,
            };
            let safe = sanitize_name(stem);
            let yaml = build_probe_rs_family_yaml(
                &format!("IAR_{}", safe),
                "IAR",
                stem,
                &parsed,
                0x2000_0000,
                0x8000,
                "armv7m",
            );
            yaml_payload = Some((format!("{}.yaml", safe), yaml));
            flash_size = parsed.dev_size as u64;
        }
    }

    let rec = ImportedChipRecord {
        name: sanitize_name(stem),
        vendor: "IAR".to_string(),
        source: format!("IAR ({})", file_path.file_name().unwrap_or_default().to_string_lossy()),
        flash_start,
        flash_size,
        ram_start: 0x2000_0000,
        ram_size: 0x8000,
        algorithms: algos,
        yaml_file: yaml_payload.as_ref().map(|(f, _)| f.clone()),
    };

    let saved = match &yaml_payload {
        Some((fname, content)) => {
            persist_yaml_record(storage_dir, rec, Some((fname, content)))?
        }
        None => persist_yaml_record(storage_dir, rec, None)?,
    };
    Ok(vec![saved])
}

#[derive(Debug, Clone, Default)]
pub struct JLinkFlashBank {
    pub name: String,
    pub base_addr: Option<u64>,
    pub max_size: Option<u64>,
    pub loader_path: String,
}

#[derive(Debug, Clone, Default)]
pub struct JLinkDeviceDef {
    pub vendor: String,
    pub name: String,
    pub core: String,
    pub ram_start: u64,
    pub ram_size: u64,
    pub banks: Vec<JLinkFlashBank>,
}

pub fn map_jlink_core_to_probe_rs(core: &str) -> &'static str {
    let up = core.trim().to_ascii_uppercase();
    if up.contains("M0") || up.contains("M1") || up.contains("ARMV6") {
        "armv6m"
    } else if up.contains("M23")
        || up.contains("M33")
        || up.contains("M55")
        || up.contains("M85")
        || up.contains("ARMV8")
    {
        "armv8m"
    } else if up.contains("M4") || up.contains("M7") || up.contains("ARMV7EM") {
        "armv7em"
    } else {
        "armv7m"
    }
}

pub fn parse_jlink_devices_xml(xml: &str) -> Vec<JLinkDeviceDef> {
    let mut reader = Reader::from_str(xml);
    reader.config_mut().trim_text(true);

    let mut out = Vec::new();
    let mut cur: Option<JLinkDeviceDef> = None;
    let mut buf = Vec::new();

    let apply_chip_info = |d: &mut JLinkDeviceDef, e: &quick_xml::events::BytesStart| {
        for attr in e.attributes().flatten() {
            let key = String::from_utf8_lossy(attr.key.as_ref()).to_ascii_lowercase();
            let val = String::from_utf8_lossy(&attr.value).trim().to_string();
            match key.as_str() {
                "vendor" => d.vendor = val,
                "name" => d.name = val,
                "core" => d.core = val,
                "workramaddr" => {
                    if let Some(v) = parse_u64_radix(&val) {
                        d.ram_start = v;
                    }
                }
                "workramsize" => {
                    if let Some(v) = parse_u64_radix(&val) {
                        d.ram_size = v;
                    }
                }
                _ => {}
            }
        }
    };

    let build_bank = |e: &quick_xml::events::BytesStart| -> JLinkFlashBank {
        let mut bank = JLinkFlashBank::default();
        for attr in e.attributes().flatten() {
            let key = String::from_utf8_lossy(attr.key.as_ref()).to_ascii_lowercase();
            let val = String::from_utf8_lossy(&attr.value).trim().to_string();
            match key.as_str() {
                "name" => bank.name = val,
                "baseaddr" => bank.base_addr = parse_u64_radix(&val),
                "maxsize" => bank.max_size = parse_u64_radix(&val),
                "loader" => bank.loader_path = val.replace('\\', "/"),
                _ => {}
            }
        }
        bank
    };

    loop {
        match reader.read_event_into(&mut buf) {
            Ok(Event::Start(e)) => {
                let tag = String::from_utf8_lossy(e.name().as_ref()).to_ascii_lowercase();
                match tag.as_str() {
                    "device" => {
                        cur = Some(JLinkDeviceDef {
                            vendor: String::from("J-Flash"),
                            ram_start: 0x2000_0000,
                            ram_size: 0x8000,
                            ..Default::default()
                        });
                    }
                    "chipinfo" => {
                        if let Some(d) = &mut cur {
                            apply_chip_info(d, &e);
                        }
                    }
                    "flashbankinfo" => {
                        if let Some(d) = &mut cur {
                            let bank = build_bank(&e);
                            if !bank.loader_path.is_empty() {
                                d.banks.push(bank);
                            }
                        }
                    }
                    _ => {}
                }
            }
            Ok(Event::Empty(e)) => {
                let tag = String::from_utf8_lossy(e.name().as_ref()).to_ascii_lowercase();
                if let Some(d) = &mut cur {
                    if tag == "chipinfo" {
                        apply_chip_info(d, &e);
                    } else if tag == "flashbankinfo" {
                        let bank = build_bank(&e);
                        if !bank.loader_path.is_empty() {
                            d.banks.push(bank);
                        }
                    }
                }
            }
            Ok(Event::End(e)) => {
                if e.name().as_ref().eq_ignore_ascii_case(b"device") {
                    if let Some(d) = cur.take() {
                        if !d.name.is_empty() {
                            out.push(d);
                        }
                    }
                }
            }
            Ok(Event::Eof) => break,
            Err(_) => break,
            _ => {}
        }
        buf.clear();
    }

    out
}

pub fn parse_jflash_project_device_hint(content: &str) -> Option<String> {
    for line in content.lines() {
        let trimmed = line.trim();
        if let Some((k, v)) = trimmed.split_once('=') {
            let kl = k.trim().to_ascii_lowercase();
            if kl == "devicename" || kl == "device" {
                let cleaned = v.trim().trim_matches('"').to_string();
                if !cleaned.is_empty() {
                    return Some(cleaned);
                }
            }
        }
    }
    None
}

fn find_loader_in_dir(base_dir: &Path, loader_rel: &str) -> Option<PathBuf> {
    let normalized = loader_rel.replace('\\', "/");
    let clean_rel = normalized.trim_start_matches('/');
    let direct = base_dir.join(clean_rel);
    if direct.is_file() {
        return Some(direct);
    }
    if let Some(file_name) = Path::new(clean_rel).file_name() {
        let sibling = base_dir.join(file_name);
        if sibling.is_file() {
            return Some(sibling);
        }
    }
    None
}

fn persist_jlink_multi_bank_target(
    storage_dir: &Path,
    chip_name: &str,
    vendor: &str,
    source: &str,
    core_type: &str,
    ram_start: u64,
    ram_size: u64,
    banks: &[(&JLinkFlashBank, &[u8])],
) -> Result<ImportedChipRecord> {
    let mut parsed_algos: Vec<(ParsedFlm, bool)> = Vec::new();
    let mut algo_names: Vec<String> = Vec::new();
    for &(bank, loader_bytes) in banks {
        let fallback = if bank.name.is_empty() {
            chip_name
        } else {
            &bank.name
        };
        if let Ok(mut parsed) = parse_flm_bytes(loader_bytes, fallback) {
            if let Some(base) = bank.base_addr {
                if let Ok(addr32) = u32::try_from(base) {
                    parsed.dev_addr = addr32;
                }
            }
            if let Some(sz) = bank.max_size {
                if sz > 0 {
                    if let Ok(sz32) = u32::try_from(sz) {
                        parsed.dev_size = sz32;
                    }
                }
            }
            algo_names.push(parsed.dev_name.clone());
            parsed_algos.push((parsed, true));
        }
    }
    if parsed_algos.is_empty() {
        return Err(anyhow!(
            "No valid CMSIS-FLM flashloader binaries parsed for {chip_name}"
        ));
    }

    let safe = sanitize_name(chip_name);
    let resolved_vendor = if vendor.trim().is_empty() {
        "J-Flash"
    } else {
        vendor.trim()
    };
    let effective_ram_size = ram_size.max(0x2000);
    let yaml = build_probe_rs_family_yaml_multi(
        &format!("JFlash_{}", safe),
        resolved_vendor,
        chip_name,
        &parsed_algos,
        ram_start,
        effective_ram_size,
        core_type,
    );
    let (flash_start, flash_size) = summarize_nvm_bounds(&parsed_algos);
    let yaml_file = format!("jflash_{}.yaml", safe);
    let rec = ImportedChipRecord {
        name: chip_name.to_string(),
        vendor: resolved_vendor.to_string(),
        source: source.to_string(),
        flash_start,
        flash_size,
        ram_start,
        ram_size: effective_ram_size,
        algorithms: algo_names,
        yaml_file: Some(yaml_file.clone()),
    };
    persist_yaml_record(storage_dir, rec, Some((&yaml_file, &yaml)))
}

fn persist_jlink_bank_target(
    storage_dir: &Path,
    chip_name: &str,
    vendor: &str,
    source: &str,
    core_type: &str,
    ram_start: u64,
    ram_size: u64,
    bank: Option<&JLinkFlashBank>,
    loader_bytes: &[u8],
    fallback_algo_name: &str,
) -> Result<ImportedChipRecord> {
    let mut parsed = parse_flm_bytes(loader_bytes, fallback_algo_name)?;
    if let Some(b) = bank {
        if let Some(base) = b.base_addr {
            if let Ok(addr32) = u32::try_from(base) {
                parsed.dev_addr = addr32;
            }
        }
        if let Some(sz) = b.max_size {
            if sz > 0 {
                if let Ok(sz32) = u32::try_from(sz) {
                    parsed.dev_size = sz32;
                }
            }
        }
    }
    let safe = sanitize_name(chip_name);
    let resolved_vendor = if vendor.trim().is_empty() {
        "J-Flash"
    } else {
        vendor.trim()
    };
    let yaml = build_probe_rs_family_yaml(
        &format!("JFlash_{}", safe),
        resolved_vendor,
        chip_name,
        &parsed,
        ram_start,
        ram_size.max(0x2000),
        core_type,
    );
    let yaml_file = format!("jflash_{}.yaml", safe);
    let rec = ImportedChipRecord {
        name: chip_name.to_string(),
        vendor: resolved_vendor.to_string(),
        source: source.to_string(),
        flash_start: parsed.dev_addr as u64,
        flash_size: parsed.dev_size as u64,
        ram_start,
        ram_size: ram_size.max(0x2000),
        algorithms: vec![parsed.dev_name],
        yaml_file: Some(yaml_file.clone()),
    };
    persist_yaml_record(storage_dir, rec, Some((&yaml_file, &yaml)))
}

pub fn import_jflash_file(
    file_path: &Path,
    storage_dir: &Path,
) -> Result<Vec<ImportedChipRecord>> {
    let ext = file_path
        .extension()
        .and_then(|e| e.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    let file_label = file_path
        .file_name()
        .unwrap_or_default()
        .to_string_lossy()
        .to_string();

    if ext == "jflash" {
        let raw = fs::read_to_string(file_path).with_context(|| format!("Read {:?}", file_path))?;
        let dev_hint = parse_jflash_project_device_hint(&raw);
        let detail = match dev_hint {
            Some(name) => format!(
                ".jflash project ('{name}') is a SEGGER J-Flash configuration file and does not embed flashloader binaries. Search '{name}' directly in built-in targets or import its JLinkDevices.xml / .zip / CMSIS .FLM pack."
            ),
            None => ".jflash project is a SEGGER configuration file without embedded flashloader binaries. Import JLinkDevices.xml, a J-Flash .zip pack, or a CMSIS .FLM/.ELF loader instead.".to_string(),
        };
        return Err(anyhow!(detail));
    }

    if ext == "xml" {
        let xml = fs::read_to_string(file_path).with_context(|| format!("Read {:?}", file_path))?;
        let devs = parse_jlink_devices_xml(&xml);
        if devs.is_empty() {
            return Err(anyhow!(
                "No <Device><ChipInfo>/<FlashBankInfo> entries found in {file_label}"
            ));
        }
        let xml_dir = file_path.parent().unwrap_or(Path::new("."));
        let mut imported = Vec::new();
        let mut last_err: Option<String> = None;

        for dev in devs {
            let core_type = map_jlink_core_to_probe_rs(&dev.core);
            let mut bank_buffers: Vec<(&JLinkFlashBank, Vec<u8>)> = Vec::new();
            for bank in &dev.banks {
                let Some(loader_path) = find_loader_in_dir(xml_dir, &bank.loader_path) else {
                    last_err = Some(format!("Loader not found: {}", bank.loader_path));
                    continue;
                };
                if let Ok(bytes) = fs::read(&loader_path) {
                    bank_buffers.push((bank, bytes));
                }
            }
            if !bank_buffers.is_empty() {
                let refs: Vec<(&JLinkFlashBank, &[u8])> = bank_buffers
                    .iter()
                    .map(|(b, bytes)| (*b, bytes.as_slice()))
                    .collect();
                match persist_jlink_multi_bank_target(
                    storage_dir,
                    &dev.name,
                    &dev.vendor,
                    &format!("J-Flash XML ({file_label})"),
                    core_type,
                    dev.ram_start,
                    dev.ram_size,
                    &refs,
                ) {
                    Ok(rec) => imported.push(rec),
                    Err(e) => last_err = Some(e.to_string()),
                }
            }
        }
        if imported.is_empty() {
            return Err(anyhow!(
                "{}",
                last_err.unwrap_or_else(|| "No CMSIS-FLM compatible loaders found for JLinkDevices.xml entries".to_string())
            ));
        }
        return Ok(imported);
    }

    if ext == "zip" {
        let f = fs::File::open(file_path).with_context(|| format!("Open {:?}", file_path))?;
        let mut archive = zip::ZipArchive::new(f).context("Invalid J-Flash .zip archive")?;

        let mut xml_contents: Vec<String> = Vec::new();
        let mut loader_map: HashMap<String, Vec<u8>> = HashMap::new();
        for i in 0..archive.len() {
            let mut entry = archive.by_index(i)?;
            if entry.is_dir() {
                continue;
            }
            let name = entry.name().replace('\\', "/");
            let lower = name.to_ascii_lowercase();
            if lower.ends_with(".xml") {
                let mut s = String::new();
                if entry.read_to_string(&mut s).is_ok() && s.contains("<ChipInfo") {
                    xml_contents.push(s);
                }
            } else if lower.ends_with(".flm") || lower.ends_with(".elf") {
                let mut buf = Vec::new();
                entry.read_to_end(&mut buf)?;
                loader_map.insert(lower, buf);
            }
        }

        let mut imported = Vec::new();
        let mut last_err: Option<String> = None;

        for xml in &xml_contents {
            for dev in parse_jlink_devices_xml(xml) {
                let core_type = map_jlink_core_to_probe_rs(&dev.core);
                let mut bank_slices: Vec<(&JLinkFlashBank, &[u8])> = Vec::new();
                for bank in &dev.banks {
                    let key = bank.loader_path.trim_start_matches('/').to_ascii_lowercase();
                    let found = loader_map.get(&key).or_else(|| {
                        let base = Path::new(&key)
                            .file_name()
                            .and_then(|s| s.to_str())
                            .unwrap_or("")
                            .to_ascii_lowercase();
                        loader_map.iter().find_map(|(k, v)| {
                            if k.ends_with(&format!("/{base}")) || k == &base {
                                Some(v)
                            } else {
                                None
                            }
                        })
                    });
                    if let Some(bytes) = found {
                        bank_slices.push((bank, bytes.as_slice()));
                    }
                }
                if !bank_slices.is_empty() {
                    match persist_jlink_multi_bank_target(
                        storage_dir,
                        &dev.name,
                        &dev.vendor,
                        &format!("J-Flash Pack ({file_label})"),
                        core_type,
                        dev.ram_start,
                        dev.ram_size,
                        &bank_slices,
                    ) {
                        Ok(rec) => imported.push(rec),
                        Err(e) => last_err = Some(e.to_string()),
                    }
                }
            }
        }

        if imported.is_empty() {
            for (path_key, bytes) in &loader_map {
                let stem = Path::new(path_key)
                    .file_stem()
                    .and_then(|s| s.to_str())
                    .unwrap_or("JFlashLoader");
                match persist_jlink_bank_target(
                    storage_dir,
                    &sanitize_name(stem),
                    "J-Flash",
                    &format!("J-Flash Pack ({file_label})"),
                    "armv7m",
                    0x2000_0000,
                    0x8000,
                    None,
                    bytes,
                    stem,
                ) {
                    Ok(rec) => imported.push(rec),
                    Err(e) => last_err = Some(e.to_string()),
                }
            }
        }

        if imported.is_empty() {
            return Err(anyhow!(
                "{}",
                last_err.unwrap_or_else(|| "No CMSIS-FLM/.ELF flashloader binaries found in archive".to_string())
            ));
        }
        return Ok(imported);
    }

    if ext == "flm" || ext == "elf" {
        let bytes = fs::read(file_path).with_context(|| format!("Read {:?}", file_path))?;
        let stem = file_path
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("JFlashLoader");
        let rec = persist_jlink_bank_target(
            storage_dir,
            &sanitize_name(stem),
            "J-Flash",
            &format!("J-Flash Loader ({file_label})"),
            "armv7m",
            0x2000_0000,
            0x8000,
            None,
            &bytes,
            stem,
        )?;
        return Ok(vec![rec]);
    }

    Err(anyhow!(
        "Unsupported J-Flash file extension '.{ext}' (supported: JLinkDevices.xml, .zip, .FLM, .elf)"
    ))
}
