mod flm;
mod rpc;
mod session;

use rpc::{RpcRequest, StdoutWriter};
use serde_json::json;
use session::DapSessionState;
use std::env;
use std::io::{self, BufRead};
use std::path::{Path, PathBuf};

fn default_storage_dir() -> PathBuf {
    if let Ok(appdata) = env::var("LOCALAPPDATA") {
        return PathBuf::from(appdata).join("CherryLink");
    }
    if let Ok(home) = env::var("HOME") {
        return PathBuf::from(home).join(".local/share/CherryLink");
    }
    env::temp_dir().join("CherryLink")
}

fn dispatch(req: RpcRequest, state: &mut DapSessionState, writer: &StdoutWriter) {
    if let Some(dir_str) = req.params.get("storage_dir").and_then(|v| v.as_str()) {
        let next = PathBuf::from(dir_str);
        if next != state.storage_dir {
            *state = DapSessionState::new(next);
        }
    }

    let res = match req.method.as_str() {
        "ping" => Ok(json!({
            "backend": "probe-rs",
            "version": env!("CARGO_PKG_VERSION"),
            "storage_dir": state.storage_dir.to_string_lossy()
        })),
        "list_probes" => Ok(state.list_probes()),
        "list_targets" => {
            let query = req
                .params
                .get("query")
                .and_then(|v| v.as_str())
                .unwrap_or("");
            let limit = req
                .params
                .get("limit")
                .and_then(|v| v.as_u64())
                .unwrap_or(80) as usize;
            Ok(state.list_targets(query, limit))
        }
        "import_keil" => {
            let path = req
                .params
                .get("path")
                .and_then(|v| v.as_str())
                .ok_or_else(|| anyhow::anyhow!("Missing path parameter"));
            path.and_then(|p| state.import_keil(Path::new(p)))
        }
        "import_iar" => {
            let path = req
                .params
                .get("path")
                .and_then(|v| v.as_str())
                .ok_or_else(|| anyhow::anyhow!("Missing path parameter"));
            path.and_then(|p| state.import_iar(Path::new(p)))
        }
        "import_jflash" => {
            let path = req
                .params
                .get("path")
                .and_then(|v| v.as_str())
                .ok_or_else(|| anyhow::anyhow!("Missing path parameter"));
            path.and_then(|p| state.import_jflash(Path::new(p)))
        }
        "connect" => state.connect(&req.params),
        "disconnect" => {
            state.disconnect();
            Ok(json!({ "disconnected": true }))
        }
        "erase_all" => state.erase_all(req.id, writer),
        "erase_range" => state.erase_range(req.id, &req.params, writer),
        "program" => state.program(req.id, &req.params, writer),
        "inspect_firmware" => state.inspect_firmware(&req.params),
        "verify" => state.verify(req.id, &req.params, writer),
        "read_flash" => state.read_flash(req.id, &req.params, writer),
        "reset_run" => state.reset_run(&req.params),
        other => Err(anyhow::anyhow!("Unknown RPC method: {other}")),
    };

    match res {
        Ok(val) => writer.send_ok(req.id, val),
        Err(err) => writer.send_err(req.id, err),
    }
}

fn main() {
    let writer = StdoutWriter::new();
    let mut state = DapSessionState::new(default_storage_dir());
    writer.send_log("info", "dap-sidecar ready (probe-rs)");

    let stdin = io::stdin();
    for line_res in stdin.lock().lines() {
        let line = match line_res {
            Ok(l) => l,
            Err(_) => break,
        };
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        match serde_json::from_str::<RpcRequest>(trimmed) {
            Ok(req) => dispatch(req, &mut state, &writer),
            Err(e) => writer.send_err(0, format!("Invalid JSON request: {e}")),
        }
    }

    state.disconnect();
}

#[cfg(test)]
mod tests {
    use super::*;
    use flm::{
        build_probe_rs_family_yaml, map_jlink_core_to_probe_rs, parse_iar_board_xml,
        parse_iar_flash_xml, parse_jflash_project_device_hint, parse_jlink_devices_xml,
        FlmSector, ParsedFlm,
    };
    use probe_rs::config::{add_target_from_yaml, families};

    #[test]
    fn test_builtin_registry_stm32f103() {
        let state = DapSessionState::new(env::temp_dir().join("cherrylink_test_sidecar"));
        let res = state.list_targets("STM32F103", 20);
        let targets = res["targets"].as_array().expect("targets array");
        assert!(!targets.is_empty(), "Expected built-in STM32F103 targets");
    }

    #[test]
    fn test_yaml_generation_loads_into_registry() {
        let parsed = ParsedFlm {
            dev_name: "TestMcu_128".to_string(),
            dev_addr: 0x0800_0000,
            dev_size: 0x20000,
            page_size: 256,
            val_empty: 0xFF,
            to_prog_ms: 500,
            to_erase_ms: 2000,
            sectors: vec![FlmSector {
                size: 0x400,
                addr: 0,
            }],
            instructions: vec![0x00, 0xBF, 0x70, 0x47], // nop; bx lr
            data_section_offset: 4,
            pc_init: Some(0),
            pc_uninit: Some(0),
            pc_erase_all: Some(0),
            pc_erase_sector: 0,
            pc_program_page: 0,
            pc_verify: None,
        };
        let yaml = build_probe_rs_family_yaml(
            "TestFamily",
            "TestVendor",
            "TestMcu_128",
            &parsed,
            0x2000_0000,
            0x5000,
            "armv7m",
        );
        add_target_from_yaml(yaml.as_bytes())
            .expect("YAML must load cleanly into probe-rs Registry");
        assert!(families()
            .iter()
            .any(|f| f.name == "TestFamily"));
    }

    #[test]
    fn test_iar_xml_parsers() {
        let board = r#"<flash_board><pass><range>CODE 0x08000000 0x0801FFFF</range><loader>$TOOLKIT_DIR$/config/flashloader/ST/FlashSTM32F10xxB.flash</loader></pass></flash_board>"#;
        let passes = parse_iar_board_xml(board);
        assert_eq!(passes.len(), 1);
        assert!(passes[0].1.contains("FlashSTM32F10xxB.flash"));

        let flash = r#"<flash_device><exe>$TOOLKIT_DIR$/config/flashloader/ST/FlashSTM32F10xxB.out</exe><page>1024</page><flash_base>0x08000000</flash_base><block>128 0x400</block></flash_device>"#;
        let desc = parse_iar_flash_xml(flash);
        assert_eq!(desc.page_size, 1024);
        assert_eq!(desc.flash_base, 0x0800_0000);
        assert!(desc.exe_path.ends_with(".out"));
    }

    #[test]
    fn test_intel_hex_and_flatten_segments() {
        let hex = ":020000040800F2\n:040000001122334452\n:04000800AABBCCDDE6\n:00000001FF\n";
        let segs = session::parse_intel_hex_segments(hex).expect("parse hex");
        assert_eq!(segs.len(), 2);
        assert_eq!(segs[0].0, 0x0800_0000);
        assert_eq!(segs[1].0, 0x0800_0008);

        let (base, flat) = session::flatten_segments(&segs, 1024 * 1024).expect("flatten");
        assert_eq!(base, 0x0800_0000);
        assert_eq!(flat.len(), 12);
        assert_eq!(&flat[0..4], &[0x11, 0x22, 0x33, 0x44]);
        assert_eq!(&flat[4..8], &[0xFF, 0xFF, 0xFF, 0xFF]);
        assert_eq!(&flat[8..12], &[0xAA, 0xBB, 0xCC, 0xDD]);
    }

    #[test]
    fn test_jlink_devices_xml_parser_and_jflash_hint() {
        let xml = r#"<DataBase>
  <Device>
    <ChipInfo Vendor="ST" Name="STM32F407VG_Custom" WorkRAMAddr="0x20000000" WorkRAMSize="0x20000" Core="JLINK_CORE_CORTEX_M4"/>
    <FlashBankInfo Name="Internal Flash" BaseAddr="0x08000000" MaxSize="0x100000" Loader="Devices/ST/STM32F4xx_1024.FLM"/>
  </Device>
</DataBase>"#;
        let devs = parse_jlink_devices_xml(xml);
        assert_eq!(devs.len(), 1);
        assert_eq!(devs[0].vendor, "ST");
        assert_eq!(devs[0].name, "STM32F407VG_Custom");
        assert_eq!(devs[0].ram_start, 0x2000_0000);
        assert_eq!(devs[0].ram_size, 0x20000);
        assert_eq!(map_jlink_core_to_probe_rs(&devs[0].core), "armv7em");
        assert_eq!(devs[0].banks.len(), 1);
        assert_eq!(devs[0].banks[0].base_addr, Some(0x0800_0000));
        assert_eq!(devs[0].banks[0].max_size, Some(0x100000));
        assert_eq!(
            devs[0].banks[0].loader_path,
            "Devices/ST/STM32F4xx_1024.FLM"
        );

        let proj = "[CPU]\nDeviceName = \"STM32H743VI\"\n";
        assert_eq!(
            parse_jflash_project_device_hint(proj).as_deref(),
            Some("STM32H743VI")
        );
    }

    fn make_srec_line(rec_type: char, addr: u32, addr_bytes: usize, data: &[u8]) -> String {
        let count = (addr_bytes + data.len() + 1) as u8;
        let mut raw = Vec::with_capacity(1 + addr_bytes + data.len());
        raw.push(count);
        for shift in (0..addr_bytes).rev() {
            raw.push(((addr >> (shift * 8)) & 0xFF) as u8);
        }
        raw.extend_from_slice(data);
        let sum: u8 = raw.iter().fold(0u8, |acc, &b| acc.wrapping_add(b));
        let csum = !sum;
        raw.push(csum);
        let mut s = format!("S{rec_type}");
        for b in raw {
            s.push_str(&format!("{b:02X}"));
        }
        s
    }

    #[test]
    fn test_srec_parse_and_load_segments() {
        // S0 + two discontinuous S3 segments at 0x08000000 and 0x08000008 + S5 + S7
        let srec_text = [
            make_srec_line('0', 0x0000, 2, b"test.srec"),
            make_srec_line('3', 0x0800_0000, 4, &[0x11, 0x22, 0x33, 0x44]),
            make_srec_line('3', 0x0800_0008, 4, &[0xAA, 0xBB, 0xCC, 0xDD]),
            make_srec_line('5', 0x0002, 2, &[]),
            make_srec_line('7', 0x0800_0000, 4, &[]),
        ]
        .join("\n");

        let segs = session::parse_srec_segments(&srec_text).expect("parse S3/S7 SREC");
        assert_eq!(segs.len(), 2);
        assert_eq!(segs[0], (0x0800_0000, vec![0x11, 0x22, 0x33, 0x44]));
        assert_eq!(segs[1], (0x0800_0008, vec![0xAA, 0xBB, 0xCC, 0xDD]));

        let (base, flat) = session::flatten_segments(&segs, 1024 * 1024).expect("flatten SREC");
        assert_eq!(base, 0x0800_0000);
        assert_eq!(&flat[0..4], &[0x11, 0x22, 0x33, 0x44]);
        assert_eq!(&flat[4..8], &[0xFF, 0xFF, 0xFF, 0xFF]);
        assert_eq!(&flat[8..12], &[0xAA, 0xBB, 0xCC, 0xDD]);

        // S1/S9 (16-bit) and S2/S8 (24-bit)
        let s19 = [
            make_srec_line('1', 0x0100, 2, &[0x5A, 0xA5]),
            make_srec_line('9', 0x0100, 2, &[]),
        ]
        .join("\n");
        let segs_s19 = session::parse_srec_segments(&s19).expect("parse S1/S9");
        assert_eq!(segs_s19, vec![(0x0100, vec![0x5A, 0xA5])]);

        let s28 = [
            make_srec_line('2', 0x12_3400, 3, &[0xDE, 0xAD]),
            make_srec_line('8', 0x12_3400, 3, &[]),
        ]
        .join("\n");
        let segs_s28 = session::parse_srec_segments(&s28).expect("parse S2/S8");
        assert_eq!(segs_s28, vec![(0x12_3400, vec![0xDE, 0xAD])]);

        // Bad checksum must fail
        let bad_srec = "S1050000AABB00\nS9030000FC\n";
        assert!(session::parse_srec_segments(bad_srec).is_err());

        // Plain BIN starting with ASCII 'S' must still be classified as BIN
        let tmp_bin = env::temp_dir().join("cherrylink_srec_guard_test.bin");
        std::fs::write(&tmp_bin, b"STM32_BIN_DATA_PAYLOAD").expect("write tmp bin");
        let (fmt, bin_segs) =
            session::load_firmware_segments(&tmp_bin, 0x0800_0000).expect("load guard bin");
        let _ = std::fs::remove_file(&tmp_bin);
        assert_eq!(fmt, "BIN");
        assert_eq!(bin_segs, vec![(0x0800_0000, b"STM32_BIN_DATA_PAYLOAD".to_vec())]);
    }
}
