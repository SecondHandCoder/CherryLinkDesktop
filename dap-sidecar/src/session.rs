use crate::flm::{
    import_iar_file, import_jflash_file, import_keil_file, load_persisted_records,
    load_persisted_targets, ImportedChipRecord,
};
use crate::rpc::StdoutWriter;
use anyhow::{anyhow, Context, Result};
use object::elf::{FileHeader32, FileHeader64, PT_LOAD};
use object::read::elf::{ElfFile, ProgramHeader};
use object::Endianness;
use probe_rs::config::{families, get_target_by_name, MemoryRegion, TargetSelector};
use probe_rs::flashing::{
    erase_all, erase_sectors, DownloadOptions, FlashProgress, ProgressEvent,
};
use probe_rs::probe::{list::Lister, WireProtocol};
use probe_rs::{MemoryInterface, Permissions, Session};
use serde::Serialize;
use serde_json::{json, Value};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};

#[derive(Debug, Serialize)]
pub struct TargetSummary {
    pub name: String,
    pub vendor: String,
    pub source: String,
    pub flash_start: u64,
    pub flash_size: u64,
    pub ram_start: u64,
    pub ram_size: u64,
    pub algorithms: Vec<String>,
}

pub struct DapSessionState {
    pub storage_dir: PathBuf,
    pub session: Option<Session>,
    pub custom_records: Vec<ImportedChipRecord>,
}

impl DapSessionState {
    pub fn new(storage_dir: PathBuf) -> Self {
        let _ = load_persisted_targets(&storage_dir);
        let custom_records = load_persisted_records(&storage_dir);
        Self {
            storage_dir,
            session: None,
            custom_records,
        }
    }

    pub fn list_probes(&self) -> Value {
        let lister = Lister::new();
        let probes = lister.list_all();
        let arr: Vec<Value> = probes
            .into_iter()
            .map(|p| {
                let is_cherrylink = p.vendor_id == 0x1A86 && p.product_id == 0x0204;
                json!({
                    "identifier": p.identifier,
                    "vid": p.vendor_id,
                    "pid": p.product_id,
                    "serial": p.serial_number,
                    "is_cherrylink": is_cherrylink
                })
            })
            .collect();
        json!({ "probes": arr })
    }

    pub fn list_targets(&self, query: &str, limit: usize) -> Value {
        let q = query.trim().to_ascii_lowercase();
        let mut prefix_hits: Vec<TargetSummary> = Vec::new();
        let mut contains_hits: Vec<TargetSummary> = Vec::new();

        // Include custom records first
        for rec in &self.custom_records {
            let matches = q.is_empty()
                || rec.name.to_ascii_lowercase().contains(&q)
                || rec.vendor.to_ascii_lowercase().contains(&q);
            if matches {
                let s = TargetSummary {
                    name: rec.name.clone(),
                    vendor: rec.vendor.clone(),
                    source: rec.source.clone(),
                    flash_start: rec.flash_start,
                    flash_size: rec.flash_size,
                    ram_start: rec.ram_start,
                    ram_size: rec.ram_size,
                    algorithms: rec.algorithms.clone(),
                };
                if !q.is_empty() && rec.name.to_ascii_lowercase().starts_with(&q) {
                    prefix_hits.push(s);
                } else {
                    contains_hits.push(s);
                }
            }
        }

        // Built-in & YAML families from global probe-rs Registry
        let fams = families();
        for family in fams.iter() {
            let vendor = family
                .manufacturer
                .as_ref()
                .map(|m| format!("{m:?}"))
                .unwrap_or_else(|| family.name.clone());
            for variant in &family.variants {
                if !q.is_empty() {
                    let nl = variant.name.to_ascii_lowercase();
                    let vl = vendor.to_ascii_lowercase();
                    let fl = family.name.to_ascii_lowercase();
                    if !nl.contains(&q) && !vl.contains(&q) && !fl.contains(&q) {
                        continue;
                    }
                }
                if prefix_hits.iter().any(|x| x.name == variant.name)
                    || contains_hits.iter().any(|x| x.name == variant.name)
                {
                    continue;
                }

                let mut flash_start = 0u64;
                let mut flash_size = 0u64;
                let mut ram_start = 0u64;
                let mut ram_size = 0u64;
                for mem in &variant.memory_map {
                    match mem {
                        MemoryRegion::Nvm(nvm) => {
                            if flash_size == 0 {
                                flash_start = nvm.range.start;
                            }
                            flash_size += nvm.range.end.saturating_sub(nvm.range.start);
                        }
                        MemoryRegion::Ram(ram) => {
                            if ram_size == 0 {
                                ram_start = ram.range.start;
                            }
                            ram_size += ram.range.end.saturating_sub(ram.range.start);
                        }
                        _ => {}
                    }
                }

                let s = TargetSummary {
                    name: variant.name.clone(),
                    vendor: vendor.clone(),
                    source: "probe-rs built-in".to_string(),
                    flash_start,
                    flash_size,
                    ram_start,
                    ram_size,
                    algorithms: variant.flash_algorithms.clone(),
                };
                if !q.is_empty() && variant.name.to_ascii_lowercase().starts_with(&q) {
                    prefix_hits.push(s);
                } else {
                    contains_hits.push(s);
                }
                if prefix_hits.len() >= limit {
                    break;
                }
            }
            if prefix_hits.len() >= limit {
                break;
            }
        }

        let mut merged = prefix_hits;
        for item in contains_hits {
            if merged.len() >= limit {
                break;
            }
            merged.push(item);
        }
        json!({ "targets": merged })
    }

    pub fn import_keil(&mut self, path: &Path) -> Result<Value> {
        let imported = import_keil_file(path, &self.storage_dir)?;
        self.custom_records = load_persisted_records(&self.storage_dir);
        Ok(json!({ "imported": imported }))
    }

    pub fn import_iar(&mut self, path: &Path) -> Result<Value> {
        let imported = import_iar_file(path, &self.storage_dir)?;
        self.custom_records = load_persisted_records(&self.storage_dir);
        Ok(json!({ "imported": imported }))
    }

    pub fn import_jflash(&mut self, path: &Path) -> Result<Value> {
        let imported = import_jflash_file(path, &self.storage_dir)?;
        self.custom_records = load_persisted_records(&self.storage_dir);
        Ok(json!({ "imported": imported }))
    }

    pub fn connect(&mut self, params: &Value) -> Result<Value> {
        self.disconnect();

        let serial = params.get("serial").and_then(|v| v.as_str()).unwrap_or("");
        let protocol = params
            .get("protocol")
            .and_then(|v| v.as_str())
            .unwrap_or("swd");
        let speed_khz = params
            .get("speed_khz")
            .and_then(|v| v.as_u64())
            .unwrap_or(4500) as u32;
        let chip = params.get("chip").and_then(|v| v.as_str()).unwrap_or("");
        let reset_mode = params
            .get("reset_mode")
            .and_then(|v| v.as_str())
            .unwrap_or("normal");

        let lister = Lister::new();
        let probes = lister.list_all();
        if probes.is_empty() {
            return Err(anyhow!("No CMSIS-DAP probe detected by probe-rs"));
        }

        let chosen = probes
            .iter()
            .find(|p| {
                p.vendor_id == 0x1A86
                    && p.product_id == 0x0204
                    && (serial.is_empty()
                        || p.serial_number
                            .as_deref()
                            .map(|s| s.eq_ignore_ascii_case(serial))
                            .unwrap_or(false))
            })
            .or_else(|| {
                probes
                    .iter()
                    .find(|p| p.vendor_id == 0x1A86 && p.product_id == 0x0204)
            })
            .ok_or_else(|| anyhow!("CherryLink CMSIS-DAP v2 probe not found"))?;

        let mut probe = chosen.open().context("Failed to open CherryLink WinUSB probe")?;
        let wire = if protocol.eq_ignore_ascii_case("jtag") {
            WireProtocol::Jtag
        } else {
            WireProtocol::Swd
        };
        probe
            .select_protocol(wire)
            .context("Failed to select SWD/JTAG protocol")?;
        let actual_speed = probe.set_speed(speed_khz.max(10)).unwrap_or(speed_khz);

        let selector = if chip.trim().is_empty() {
            TargetSelector::Auto
        } else {
            let target = get_target_by_name(chip.trim())
                .map_err(|e| anyhow!("Target '{}' lookup failed: {e}", chip.trim()))?;
            TargetSelector::Specified(target)
        };
        let perms = Permissions::new().allow_erase_all();

        let session = if reset_mode == "under_reset" || reset_mode == "hardware" {
            probe
                .attach_under_reset(selector, perms)
                .map_err(|e| anyhow!("Attach under reset failed: {e}"))?
        } else {
            probe
                .attach(selector, perms)
                .map_err(|e| anyhow!("Attach failed: {e}"))?
        };

        let target_name = session.target().name.clone();
        let arch = format!("{:?}", session.architecture());
        let mut flash_start = 0u64;
        let mut flash_size = 0u64;
        for mem in &session.target().memory_map {
            if let MemoryRegion::Nvm(nvm) = mem {
                if flash_size == 0 {
                    flash_start = nvm.range.start;
                }
                flash_size += nvm.range.end.saturating_sub(nvm.range.start);
            }
        }

        self.session = Some(session);
        Ok(json!({
            "target": target_name,
            "architecture": arch,
            "actual_speed_khz": actual_speed,
            "flash_start": flash_start,
            "flash_size": flash_size
        }))
    }

    pub fn disconnect(&mut self) {
        self.session.take();
    }

    fn require_session(&mut self) -> Result<&mut Session> {
        self.session
            .as_mut()
            .ok_or_else(|| anyhow!("No active target session; click Connect first"))
    }

    pub fn erase_all(&mut self, req_id: u64, writer: &StdoutWriter) -> Result<Value> {
        let sess = self.require_session()?;
        writer.send_progress(req_id, "erase", 5, 0, 100, "Erasing full chip...");
        erase_all(sess, make_progress(req_id, "erase", writer))
            .map_err(|e| anyhow!("Full chip erase failed: {e}"))?;
        writer.send_progress(req_id, "erase", 100, 100, 100, "Erase complete");
        Ok(json!({ "status": "erased" }))
    }

    pub fn erase_range(&mut self, req_id: u64, params: &Value, writer: &StdoutWriter) -> Result<Value> {
        let address = params
            .get("address")
            .and_then(|v| v.as_u64())
            .ok_or_else(|| anyhow!("Missing erase address"))?;
        let length = params
            .get("length")
            .and_then(|v| v.as_u64())
            .unwrap_or(4096)
            .max(1);

        let sess = self.require_session()?;
        let sectors = compute_sector_indices(sess, address, length)?;
        if sectors.is_empty() {
            return Err(anyhow!("Address range does not map to target Flash sectors"));
        }
        writer.send_progress(req_id, "erase", 10, 0, length, "Erasing sectors...");
        erase_sectors(
            sess,
            make_progress(req_id, "erase", writer),
            sectors[0],
            sectors.len(),
        )
        .map_err(|e| anyhow!("Sector erase failed: {e}"))?;
        writer.send_progress(req_id, "erase", 100, length, length, "Sector erase complete");
        Ok(json!({ "erased_sectors": sectors.len() }))
    }

    pub fn program(&mut self, req_id: u64, params: &Value, writer: &StdoutWriter) -> Result<Value> {
        let path_str = params
            .get("path")
            .and_then(|v| v.as_str())
            .ok_or_else(|| anyhow!("Missing firmware file path"))?;
        let path = Path::new(path_str);
        let base_addr = params.get("base_address").and_then(|v| v.as_u64());
        let verify = params
            .get("verify")
            .and_then(|v| v.as_bool())
            .unwrap_or(true);
        let reset_after = params
            .get("reset_after")
            .and_then(|v| v.as_bool())
            .unwrap_or(true);
        let chip_erase = params
            .get("chip_erase")
            .and_then(|v| v.as_bool())
            .unwrap_or(false);

        let sess = self.require_session()?;
        let nvm_ranges = collect_target_nvm_ranges(sess);
        let nvm_count = nvm_ranges.len();
        let ram_ranges = collect_target_ram_ranges(sess);
        let writable_ranges: Vec<(u64, u64)> = {
            let mut combined = nvm_ranges.clone();
            combined.extend(ram_ranges);
            combined.sort_by_key(|&(s, _)| s);
            combined
        };

        let (fmt, segs) = load_firmware_segments(path, base_addr.unwrap_or(0x0800_0000))?;
        let mut loader = sess.target().flash_loader();
        for (addr, data) in &segs {
            let chunks = split_segment_by_nvm_regions(&writable_ranges, *addr, data).map_err(|e| {
                anyhow!("Failed to stage {fmt} segment @ 0x{addr:08X}..0x{:08X}: {e}", addr.saturating_add(data.len() as u64))
            })?;
            for (chunk_addr, chunk_data) in chunks {
                loader.add_data(chunk_addr, chunk_data).map_err(|e| {
                    anyhow!("Failed to stage {fmt} chunk @ 0x{chunk_addr:08X}: {e}")
                })?;
            }
        }

        // probe-rs 0.27 clears do_chip_erase after the first Flasher::run_erase_all,
        // which would skip erasing secondary Flash banks (e.g. DFlash) on multi-Flash MCUs.
        let mut opts = DownloadOptions::default();
        if chip_erase && nvm_count > 1 {
            writer.send_progress(req_id, "erase", 0, 0, 100, "Erasing all Flash banks...");
            erase_all(sess, make_progress(req_id, "erase", writer))
                .map_err(|e| anyhow!("Full chip erase failed: {e}"))?;
            opts.do_chip_erase = false;
        } else {
            opts.do_chip_erase = chip_erase;
        }
        opts.verify = verify;
        opts.progress = Some(make_progress(req_id, "program", writer));

        loader
            .commit(sess, opts)
            .map_err(|e| anyhow!("Flash programming failed: {e}"))?;

        if reset_after {
            let mut core = sess.core(0)?;
            let _ = core.reset();
        }
        writer.send_progress(req_id, "program", 100, 100, 100, "Programming complete");
        Ok(json!({ "verified": verify, "reset": reset_after, "chip_erase": chip_erase }))
    }

    pub fn inspect_firmware(&self, params: &Value) -> Result<Value> {
        let path_str = params
            .get("path")
            .and_then(|v| v.as_str())
            .ok_or_else(|| anyhow!("Missing firmware file path"))?;
        let base_addr = params
            .get("base_address")
            .and_then(|v| v.as_u64())
            .unwrap_or(0x0800_0000);
        let out_path = params
            .get("output_path")
            .and_then(|v| v.as_str())
            .ok_or_else(|| anyhow!("Missing output_path"))?;

        let (fmt, segs) = load_firmware_segments(Path::new(path_str), base_addr)?;
        let seg_count = segs.len();
        let (flat_base, flat_bytes) = flatten_segments(&segs, 16 * 1024 * 1024)?;
        if let Some(parent) = Path::new(out_path).parent() {
            if !parent.as_os_str().is_empty() {
                let _ = fs::create_dir_all(parent);
            }
        }
        fs::write(out_path, &flat_bytes)?;
        Ok(json!({
            "format": fmt,
            "base_address": flat_base,
            "total_bytes": flat_bytes.len(),
            "segment_count": seg_count,
            "output_path": out_path
        }))
    }

    pub fn verify(&mut self, req_id: u64, params: &Value, writer: &StdoutWriter) -> Result<Value> {
        let path_str = params
            .get("path")
            .and_then(|v| v.as_str())
            .ok_or_else(|| anyhow!("Missing firmware file path"))?;
        let path = Path::new(path_str);
        let base_addr = params
            .get("base_address")
            .and_then(|v| v.as_u64())
            .unwrap_or(0x0800_0000);
        let dump_out_path = params.get("dump_output_path").and_then(|v| v.as_str());

        let (fmt, segs) = load_firmware_segments(path, base_addr)?;
        let total_fw_bytes: usize = segs.iter().map(|(_, d)| d.len()).sum();

        let sess = self.require_session()?;
        let primary_addr = segs.first().map(|(a, _)| *a).unwrap_or(base_addr);

        let nvm_ranges = collect_target_nvm_ranges(sess);
        let nvm_region: Option<(u64, u64)> = if !nvm_ranges.is_empty() {
            let start_idx = nvm_ranges
                .iter()
                .position(|&(s, e)| primary_addr >= s && primary_addr < e)
                .unwrap_or(0);
            let region_start = nvm_ranges[start_idx].0;
            let mut region_end = nvm_ranges[start_idx].1;
            for &(s, e) in &nvm_ranges[start_idx + 1..] {
                if s <= region_end && e.saturating_sub(region_start) <= 16 * 1024 * 1024 {
                    region_end = region_end.max(e);
                } else {
                    break;
                }
            }
            Some((region_start, region_end.saturating_sub(region_start)))
        } else {
            None
        };

        let (read_start, read_len) = match nvm_region {
            Some((start, len)) if len <= 16 * 1024 * 1024 => (start, len as usize),
            _ => {
                let (flat_base, flat) = flatten_segments(&segs, 16 * 1024 * 1024)?;
                (flat_base, flat.len())
            }
        };

        let mut core = sess.core(0)?;
        let mut chip_buf = vec![0u8; read_len];
        let total = read_len as u64;
        let mut off = 0usize;
        while off < read_len {
            let n = (read_len - off).min(4096);
            core.read_8(read_start + off as u64, &mut chip_buf[off..off + n])?;
            off += n;
            let pct = ((off as u64 * 100) / total.max(1)) as u32;
            writer.send_progress(
                req_id,
                "verify",
                pct,
                off as u64,
                total,
                "Reading chip Flash for full verify...",
            );
        }

        if let Some(dump_path) = dump_out_path {
            if !dump_path.is_empty() {
                let _ = fs::write(dump_path, &chip_buf);
            }
        }

        let read_end = read_start.saturating_add(read_len as u64);
        let mut mismatch_count = 0usize;
        let mut first_mismatch: Option<(u64, u8, u8)> = None;

        for (seg_addr, seg_bytes) in &segs {
            let seg_end = seg_addr.saturating_add(seg_bytes.len() as u64);
            if *seg_addr >= read_start && seg_end <= read_end {
                let base_off = (*seg_addr - read_start) as usize;
                for (i, &exp) in seg_bytes.iter().enumerate() {
                    let got = chip_buf[base_off + i];
                    if exp != got {
                        mismatch_count += 1;
                        if first_mismatch.is_none() {
                            first_mismatch = Some((*seg_addr + i as u64, exp, got));
                        }
                    }
                }
            } else {
                let mut seg_actual = vec![0u8; seg_bytes.len()];
                let mut soff = 0usize;
                while soff < seg_bytes.len() {
                    let n = (seg_bytes.len() - soff).min(4096);
                    core.read_8(*seg_addr + soff as u64, &mut seg_actual[soff..soff + n])?;
                    soff += n;
                }
                for (i, (&exp, &got)) in seg_bytes.iter().zip(seg_actual.iter()).enumerate() {
                    if exp != got {
                        mismatch_count += 1;
                        if first_mismatch.is_none() {
                            first_mismatch = Some((*seg_addr + i as u64, exp, got));
                        }
                    }
                }
            }
        }

        if let Some((addr, exp, got)) = first_mismatch {
            return Err(anyhow!(
                "Verify mismatch at 0x{:08X}: file 0x{:02X} != chip 0x{:02X} ({} mismatch(es) across {} bytes)",
                addr,
                exp,
                got,
                mismatch_count,
                total_fw_bytes
            ));
        }

        Ok(json!({
            "bytes_verified": total_fw_bytes,
            "chip_bytes_read": chip_buf.len(),
            "flash_start": read_start,
            "format": fmt,
            "dump_output_path": dump_out_path.unwrap_or("")
        }))
    }

    pub fn read_flash(&mut self, req_id: u64, params: &Value, writer: &StdoutWriter) -> Result<Value> {
        let address = params
            .get("address")
            .and_then(|v| v.as_u64())
            .ok_or_else(|| anyhow!("Missing read address"))?;
        let length = params
            .get("length")
            .and_then(|v| v.as_u64())
            .ok_or_else(|| anyhow!("Missing read length"))? as usize;
        let out_path = params
            .get("output_path")
            .and_then(|v| v.as_str())
            .ok_or_else(|| anyhow!("Missing output_path"))?;

        let sess = self.require_session()?;
        let mut core = sess.core(0)?;
        let mut buf = vec![0u8; length];
        let mut off = 0usize;
        while off < length {
            let n = (length - off).min(4096);
            core.read_8(address + off as u64, &mut buf[off..off + n])?;
            off += n;
            let pct = ((off as u64 * 100) / (length as u64).max(1)) as u32;
            writer.send_progress(req_id, "read", pct, off as u64, length as u64, "Reading target Flash...");
        }
        fs::write(out_path, &buf)?;
        Ok(json!({ "bytes_read": length, "output_path": out_path }))
    }

    pub fn reset_run(&mut self, params: &Value) -> Result<Value> {
        let mode = params
            .get("mode")
            .and_then(|v| v.as_str())
            .unwrap_or("software");
        let sess = self.require_session()?;
        let mut core = sess.core(0)?;
        if mode == "hardware" {
            core.reset()?;
        } else {
            core.reset()?;
        }
        Ok(json!({ "reset": mode }))
    }
}

fn collect_target_nvm_ranges(sess: &Session) -> Vec<(u64, u64)> {
    let mut non_alias: Vec<(u64, u64)> = Vec::new();
    let mut all_nvm: Vec<(u64, u64)> = Vec::new();
    for mem in &sess.target().memory_map {
        if let MemoryRegion::Nvm(nvm) = mem {
            if nvm.range.end > nvm.range.start {
                let r = (nvm.range.start, nvm.range.end);
                all_nvm.push(r);
                if !nvm.is_alias {
                    non_alias.push(r);
                }
            }
        }
    }
    let mut out = if non_alias.is_empty() {
        all_nvm
    } else {
        non_alias
    };
    out.sort_by_key(|&(s, _)| s);
    out.dedup();
    out
}

fn collect_target_ram_ranges(sess: &Session) -> Vec<(u64, u64)> {
    let mut out: Vec<(u64, u64)> = Vec::new();
    for mem in &sess.target().memory_map {
        if let MemoryRegion::Ram(ram) = mem {
            if ram.range.end > ram.range.start {
                out.push((ram.range.start, ram.range.end));
            }
        }
    }
    out.sort_by_key(|&(s, _)| s);
    out.dedup();
    out
}

pub(crate) fn split_segment_by_nvm_regions<'a>(
    nvm_ranges: &[(u64, u64)],
    addr: u64,
    data: &'a [u8],
) -> Result<Vec<(u64, &'a [u8])>> {
    if data.is_empty() {
        return Ok(Vec::new());
    }
    let mut sorted: Vec<(u64, u64)> = nvm_ranges
        .iter()
        .copied()
        .filter(|&(s, e)| e > s)
        .collect();
    sorted.sort_by_key(|&(s, _)| s);

    let end = addr
        .checked_add(data.len() as u64)
        .ok_or_else(|| anyhow!("Segment address overflow at 0x{addr:08X}"))?;
    let mut cur = addr;
    let mut chunks: Vec<(u64, &'a [u8])> = Vec::new();

    while cur < end {
        if let Some(&(_, re)) = sorted.iter().find(|&&(rs, re)| cur >= rs && cur < re) {
            let chunk_end = end.min(re);
            let off0 = (cur - addr) as usize;
            let off1 = (chunk_end - addr) as usize;
            chunks.push((cur, &data[off0..off1]));
            cur = chunk_end;
        } else {
            let next_start = sorted
                .iter()
                .filter_map(|&(rs, _)| if rs > cur { Some(rs) } else { None })
                .min();
            let miss_end = next_start.map(|s| end.min(s)).unwrap_or(end);
            let covered_str = if sorted.is_empty() {
                "<none>".to_string()
            } else {
                sorted
                    .iter()
                    .map(|&(s, e)| format!("0x{s:08X}..0x{e:08X}"))
                    .collect::<Vec<_>>()
                    .join(", ")
            };
            return Err(anyhow!(
                "No Flash/NVM memory region covers 0x{cur:08X}..0x{miss_end:08X} (target regions: {covered_str}). If using a multi-Flash MCU (e.g. Main + DFlash), re-import its Keil .pack / J-Flash pack to register all Flash banks."
            ));
        }
    }
    Ok(chunks)
}

fn strip_utf8_bom(raw: &[u8]) -> &[u8] {
    raw.strip_prefix(&[0xEF, 0xBB, 0xBF]).unwrap_or(raw)
}

fn is_srec_extension(ext: &str) -> bool {
    matches!(
        ext,
        "srec" | "s19" | "s28" | "s37" | "mot" | "s1" | "s2" | "s3" | "sx"
    )
}

fn is_hex_extension(ext: &str) -> bool {
    matches!(ext, "hex" | "ihex" | "ihx")
}

fn is_elf_extension(ext: &str) -> bool {
    matches!(ext, "elf" | "axf" | "out")
}

fn looks_like_srec(raw: &[u8]) -> bool {
    let stripped = strip_utf8_bom(raw);
    let first_line = stripped
        .split(|&b| b == b'\n')
        .map(|l| l.trim_ascii())
        .find(|l| !l.is_empty());
    let Some(line) = first_line else {
        return false;
    };
    if line.len() < 10 || line.len() % 2 != 0 {
        return false;
    }
    if line[0] != b'S' || !matches!(line[1], b'0'..=b'9') {
        return false;
    }
    if !line[2..].iter().all(|b| b.is_ascii_hexdigit()) {
        return false;
    }
    let Ok(count_str) = std::str::from_utf8(&line[2..4]) else {
        return false;
    };
    let Ok(count) = u8::from_str_radix(count_str, 16) else {
        return false;
    };
    if count < 3 || (count as usize) * 2 + 4 != line.len() {
        return false;
    }
    let mut sum = 0u8;
    for pair in line[2..].chunks_exact(2) {
        let Ok(s) = std::str::from_utf8(pair) else {
            return false;
        };
        let Ok(b) = u8::from_str_radix(s, 16) else {
            return false;
        };
        sum = sum.wrapping_add(b);
    }
    sum == 0xFF
}

fn parse_hex_bytes(hex: &str, line_no: usize) -> Result<Vec<u8>> {
    if hex.len() % 2 != 0 {
        return Err(anyhow!("Intel HEX odd character count on line {line_no}"));
    }
    let mut out = Vec::with_capacity(hex.len() / 2);
    let raw = hex.as_bytes();
    for i in (0..raw.len()).step_by(2) {
        let s = std::str::from_utf8(&raw[i..i + 2])
            .map_err(|_| anyhow!("Invalid HEX encoding on line {line_no}"))?;
        let b = u8::from_str_radix(s, 16)
            .map_err(|_| anyhow!("Invalid HEX byte '{s}' on line {line_no}"))?;
        out.push(b);
    }
    Ok(out)
}

pub(crate) fn parse_intel_hex_segments(text: &str) -> Result<Vec<(u64, Vec<u8>)>> {
    let mut upper_linear: u64 = 0;
    let mut upper_seg: u64 = 0;
    let mut segments: Vec<(u64, Vec<u8>)> = Vec::new();

    for (idx, line) in text.lines().enumerate() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let body = trimmed
            .strip_prefix(':')
            .ok_or_else(|| anyhow!("Invalid Intel HEX line {} (missing ':')", idx + 1))?;
        let rec = parse_hex_bytes(body, idx + 1)?;
        if rec.len() < 5 {
            return Err(anyhow!("Truncated Intel HEX record on line {}", idx + 1));
        }
        let count = rec[0] as usize;
        if rec.len() != 5 + count {
            return Err(anyhow!("Intel HEX length mismatch on line {}", idx + 1));
        }
        let sum: u8 = rec.iter().fold(0u8, |acc, &b| acc.wrapping_add(b));
        if sum != 0 {
            return Err(anyhow!("Intel HEX checksum mismatch on line {}", idx + 1));
        }

        let offset = ((rec[1] as u64) << 8) | (rec[2] as u64);
        let rec_type = rec[3];
        let payload = &rec[4..4 + count];

        match rec_type {
            0x00 => {
                let abs_addr = upper_linear + upper_seg + offset;
                if let Some((last_addr, last_data)) = segments.last_mut() {
                    if last_addr.saturating_add(last_data.len() as u64) == abs_addr {
                        last_data.extend_from_slice(payload);
                        continue;
                    }
                }
                segments.push((abs_addr, payload.to_vec()));
            }
            0x01 => break,
            0x02 if payload.len() == 2 => {
                upper_seg = (((payload[0] as u64) << 8) | (payload[1] as u64)) << 4;
                upper_linear = 0;
            }
            0x04 if payload.len() == 2 => {
                upper_linear = (((payload[0] as u64) << 8) | (payload[1] as u64)) << 16;
                upper_seg = 0;
            }
            _ => {}
        }
    }

    if segments.is_empty() {
        return Err(anyhow!("No data records found in Intel HEX file"));
    }
    merge_sorted_segments(segments)
}

pub(crate) fn parse_srec_segments(text: &str) -> Result<Vec<(u64, Vec<u8>)>> {
    let clean = text.strip_prefix('\u{FEFF}').unwrap_or(text);
    let mut segments: Vec<(u64, Vec<u8>)> = Vec::new();

    for (idx, line) in clean.lines().enumerate() {
        let line_no = idx + 1;
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let bytes = trimmed.as_bytes();
        if bytes.len() < 4 || bytes[0] != b'S' || !matches!(bytes[1], b'0'..=b'9') {
            return Err(anyhow!("Invalid SREC line {line_no} (expected 'S0'..'S9')"));
        }
        let rec_type = bytes[1] as char;
        let rec = parse_hex_bytes(&trimmed[2..], line_no)
            .map_err(|e| anyhow!("Invalid SREC record on line {line_no}: {e}"))?;
        if rec.len() < 4 {
            return Err(anyhow!("Truncated SREC record on line {line_no}"));
        }
        let count = rec[0] as usize;
        if count != rec.len() - 1 {
            return Err(anyhow!("SREC byte count mismatch on line {line_no}"));
        }
        let sum: u8 = rec.iter().fold(0u8, |acc, &b| acc.wrapping_add(b));
        if sum != 0xFF {
            return Err(anyhow!("SREC checksum mismatch on line {line_no}"));
        }

        match rec_type {
            '0' => {
                if count < 3 {
                    return Err(anyhow!("Invalid S0 header record on line {line_no}"));
                }
            }
            '1' | '2' | '3' => {
                let addr_bytes = match rec_type {
                    '1' => 2usize,
                    '2' => 3usize,
                    _ => 4usize,
                };
                if count < addr_bytes + 1 {
                    return Err(anyhow!("Truncated S{rec_type} address on line {line_no}"));
                }
                let mut addr = 0u64;
                for &b in &rec[1..1 + addr_bytes] {
                    addr = (addr << 8) | (b as u64);
                }
                let payload = &rec[1 + addr_bytes..rec.len() - 1];
                if !payload.is_empty() {
                    if let Some((last_addr, last_data)) = segments.last_mut() {
                        if last_addr.saturating_add(last_data.len() as u64) == addr {
                            last_data.extend_from_slice(payload);
                            continue;
                        }
                    }
                    segments.push((addr, payload.to_vec()));
                }
            }
            '5' | '6' => {}
            '7' | '8' | '9' => break,
            other => {
                return Err(anyhow!("Unsupported SREC type 'S{other}' on line {line_no}"));
            }
        }
    }

    if segments.is_empty() {
        return Err(anyhow!("No data records found in SREC file"));
    }
    merge_sorted_segments(segments)
}

fn parse_elf_segments(raw: &[u8]) -> Result<Vec<(u64, Vec<u8>)>> {
    if raw.len() < 16 || &raw[0..4] != b"\x7fELF" {
        return Err(anyhow!("Invalid ELF/AXF header"));
    }
    let class = raw[4];
    let mut segs: Vec<(u64, Vec<u8>)> = Vec::new();
    match class {
        1 => {
            let elf = ElfFile::<FileHeader32<Endianness>>::parse(raw)
                .map_err(|e| anyhow!("Failed to parse ELF32: {e}"))?;
            let endian = elf.endian();
            for ph in elf.elf_program_headers() {
                if ph.p_type(endian) != PT_LOAD || ph.p_filesz(endian) == 0 {
                    continue;
                }
                let data = ph
                    .data(endian, raw)
                    .map_err(|_| anyhow!("Truncated ELF32 PT_LOAD segment"))?;
                let paddr = ph.p_paddr(endian) as u64;
                let vaddr = ph.p_vaddr(endian) as u64;
                let addr = if paddr != 0 { paddr } else { vaddr };
                segs.push((addr, data.to_vec()));
            }
        }
        2 => {
            let elf = ElfFile::<FileHeader64<Endianness>>::parse(raw)
                .map_err(|e| anyhow!("Failed to parse ELF64: {e}"))?;
            let endian = elf.endian();
            for ph in elf.elf_program_headers() {
                if ph.p_type(endian) != PT_LOAD || ph.p_filesz(endian) == 0 {
                    continue;
                }
                let data = ph
                    .data(endian, raw)
                    .map_err(|_| anyhow!("Truncated ELF64 PT_LOAD segment"))?;
                let paddr = ph.p_paddr(endian);
                let vaddr = ph.p_vaddr(endian);
                let addr = if paddr != 0 { paddr } else { vaddr };
                segs.push((addr, data.to_vec()));
            }
        }
        _ => return Err(anyhow!("Unsupported ELF class {class}")),
    }
    if segs.is_empty() {
        return Err(anyhow!("No PT_LOAD firmware segments found in ELF/AXF"));
    }
    merge_sorted_segments(segs)
}

fn merge_sorted_segments(mut segs: Vec<(u64, Vec<u8>)>) -> Result<Vec<(u64, Vec<u8>)>> {
    segs.sort_by_key(|(addr, _)| *addr);
    let mut merged: Vec<(u64, Vec<u8>)> = Vec::new();
    for (addr, data) in segs {
        if data.is_empty() {
            continue;
        }
        if let Some((last_addr, last_data)) = merged.last_mut() {
            let last_end = last_addr.saturating_add(last_data.len() as u64);
            if addr == last_end {
                last_data.extend_from_slice(&data);
                continue;
            }
        }
        merged.push((addr, data));
    }
    Ok(merged)
}

pub(crate) fn load_firmware_segments(
    path: &Path,
    fallback_base_addr: u64,
) -> Result<(String, Vec<(u64, Vec<u8>)>)> {
    let ext = path
        .extension()
        .and_then(|e| e.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    let raw = fs::read(path).with_context(|| format!("Failed to read {}", path.display()))?;
    let stripped = strip_utf8_bom(&raw);
    if (raw.len() >= 4 && &raw[0..4] == b"\x7fELF") || is_elf_extension(&ext) {
        return Ok(("ELF".to_string(), parse_elf_segments(&raw)?));
    }
    if is_hex_extension(&ext)
        || stripped.iter().find(|&&b| !b.is_ascii_whitespace()) == Some(&b':')
    {
        let text = String::from_utf8(raw).map_err(|_| anyhow!("Intel HEX is not valid UTF-8"))?;
        return Ok((
            "HEX".to_string(),
            parse_intel_hex_segments(text.trim_start_matches('\u{FEFF}'))?,
        ));
    }
    if is_srec_extension(&ext) || looks_like_srec(&raw) {
        let text = String::from_utf8(raw).map_err(|_| anyhow!("SREC file is not valid UTF-8"))?;
        return Ok(("SREC".to_string(), parse_srec_segments(&text)?));
    }
    if raw.is_empty() {
        return Err(anyhow!("Firmware BIN file is empty"));
    }
    Ok(("BIN".to_string(), vec![(fallback_base_addr, raw)]))
}

pub(crate) fn flatten_segments(
    segments: &[(u64, Vec<u8>)],
    max_span: usize,
) -> Result<(u64, Vec<u8>)> {
    let first = segments
        .first()
        .ok_or_else(|| anyhow!("No firmware segments to flatten"))?;
    let base = first.0;
    let mut max_end = base.saturating_add(first.1.len() as u64);
    for (addr, data) in segments {
        if *addr < base || addr.saturating_sub(base) as usize >= max_span {
            continue;
        }
        let end = addr.saturating_add(data.len() as u64);
        if end.saturating_sub(base) <= max_span as u64 {
            max_end = max_end.max(end);
        }
    }
    let span = max_end.saturating_sub(base) as usize;
    let mut flat = vec![0xFFu8; span];
    for (addr, data) in segments {
        if *addr < base {
            continue;
        }
        let off = addr.saturating_sub(base) as usize;
        if off + data.len() <= flat.len() {
            flat[off..off + data.len()].copy_from_slice(data);
        }
    }
    Ok((base, flat))
}

fn compute_sector_indices(sess: &Session, address: u64, length: u64) -> Result<Vec<usize>> {
    let mut indices = Vec::new();
    let end = address.saturating_add(length);
    for mem in &sess.target().memory_map {
        if let MemoryRegion::Nvm(nvm) = mem {
            if address >= nvm.range.start && address < nvm.range.end {
                let mut cur = nvm.range.start;
                let mut idx = 0usize;
                let sector_size = 4096u64;
                while cur < nvm.range.end {
                    let sec_end = (cur + sector_size).min(nvm.range.end);
                    if sec_end > address && cur < end {
                        indices.push(idx);
                    }
                    cur = sec_end;
                    idx += 1;
                }
            }
        }
    }
    Ok(indices)
}

fn make_progress(req_id: u64, stage: &'static str, writer: &StdoutWriter) -> FlashProgress {
    let w = writer.clone();
    let total_prog_bytes = Arc::new(Mutex::new(0u64));
    let done_prog_bytes = Arc::new(Mutex::new(0u64));
    let total_erase_bytes = Arc::new(Mutex::new(0u64));
    let done_erase_bytes = Arc::new(Mutex::new(0u64));

    FlashProgress::new(move |event| match event {
        ProgressEvent::Initialized { phases, .. } => {
            let prog_sum: u64 = phases
                .iter()
                .flat_map(|ph| ph.pages().iter())
                .map(|p| p.size() as u64)
                .sum();
            let erase_sum: u64 = phases
                .iter()
                .flat_map(|ph| ph.sectors().iter())
                .map(|s| s.size())
                .sum();
            if let Ok(mut t) = total_prog_bytes.lock() {
                *t = prog_sum.max(1);
            }
            if let Ok(mut d) = done_prog_bytes.lock() {
                *d = 0;
            }
            if let Ok(mut t) = total_erase_bytes.lock() {
                *t = erase_sum.max(1);
            }
            if let Ok(mut d) = done_erase_bytes.lock() {
                *d = 0;
            }
            let init_total = if stage == "erase" && erase_sum > 0 {
                erase_sum
            } else {
                prog_sum
            };
            w.send_progress(req_id, stage, 0, 0, init_total, "Initialized flash layout");
        }
        ProgressEvent::PageProgrammed { size, .. } => {
            let total = total_prog_bytes.lock().map(|g| *g).unwrap_or(1);
            let done = {
                let mut d = done_prog_bytes.lock().unwrap();
                *d += size as u64;
                *d
            };
            let pct = ((done * 100) / total).min(100) as u32;
            w.send_progress(req_id, "program", pct, done, total, "Programming Flash...");
        }
        ProgressEvent::SectorErased { size, .. } => {
            let total = total_erase_bytes.lock().map(|g| *g).unwrap_or(1);
            let done = {
                let mut d = done_erase_bytes.lock().unwrap();
                *d += size as u64;
                *d
            };
            let pct = ((done * 100) / total).min(100) as u32;
            w.send_progress(req_id, "erase", pct, done, total, "Erasing sectors...");
        }
        ProgressEvent::FinishedProgramming => {
            let total = total_prog_bytes.lock().map(|g| *g).unwrap_or(100);
            w.send_progress(req_id, "program", 100, total, total, "Programming finished");
        }
        _ => {}
    })
}
