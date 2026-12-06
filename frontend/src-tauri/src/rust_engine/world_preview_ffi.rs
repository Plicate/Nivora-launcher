use std::ffi::CString;
use std::os::raw::{c_char, c_int, c_uint, c_ulonglong, c_void};
use std::path::Path;
use std::sync::Once;

use super::world_preview::Rendered;

#[repr(C)]
struct WpRenderedOut {
    rgba: *mut u8,
    rgba_len: c_ulonglong,
    width: c_int,
    height: c_int,
    has_focus: c_int,
    fx0: c_int,
    fy0: c_int,
    fx1: c_int,
    fy1: c_int,
    has_spawn: c_int,
    spawn_x: c_int,
    spawn_y: c_int,
    top_faces: c_ulonglong,
    side_faces: c_ulonglong,
}

extern "C" {
    fn wp_init(atlas: *const u8, atlas_len: c_ulonglong, atlas_width: c_int) -> c_int;
    fn wp_collect(
        world_dir: *const c_char,
        min_x: c_int,
        min_z: c_int,
        max_x: c_int,
        max_z: c_int,
        step: c_int,
        top_only: c_int,
        workers: c_uint,
        out_buf: *mut *mut u8,
        out_len: *mut c_ulonglong,
        out_columns: *mut c_ulonglong,
        out_blocks: *mut c_ulonglong,
        err: *mut c_char,
        err_len: c_uint,
    ) -> c_int;
    fn wp_render(
        mode: c_int,
        packed: *const u8,
        packed_len: c_ulonglong,
        step: c_int,
        spawn_x: c_int,
        spawn_z: c_int,
        win_x0: c_int,
        win_z0: c_int,
        win_w: c_int,
        block_px: c_int,
        out: *mut WpRenderedOut,
        err: *mut c_char,
        err_len: c_uint,
    ) -> c_int;
    fn wp_encode_png(
        rgba: *const u8,
        width: c_uint,
        height: c_uint,
        out_buf: *mut *mut u8,
        out_len: *mut c_ulonglong,
        err: *mut c_char,
        err_len: c_uint,
    ) -> c_int;
    fn wp_free(ptr: *mut c_void);
}

fn workers() -> c_uint {
    std::thread::available_parallelism()
        .map(|count| count.get() as c_uint)
        .unwrap_or(1)
}

fn err_text(err: &[c_char; 256]) -> String {
    let bytes: Vec<u8> = err
        .iter()
        .take_while(|&&value| value != 0)
        .map(|&value| value as u8)
        .collect();
    String::from_utf8_lossy(&bytes).into_owned()
}

fn ensure_init() {
    static INIT: Once = Once::new();
    INIT.call_once(|| {
        let decoder = png::Decoder::new(std::io::Cursor::new(
            super::world_preview_textures::ATLAS_PNG,
        ));
        let mut reader = decoder.read_info().expect("атлас текстур блоков читается");
        let mut raw = vec![0u8; reader.output_buffer_size()];
        let info = reader
            .next_frame(&mut raw)
            .expect("атлас текстур блоков декодируется");
        let rc = unsafe {
            wp_init(
                raw[..info.buffer_size()].as_ptr(),
                info.buffer_size() as c_ulonglong,
                info.width as c_int,
            )
        };
        if rc != 0 {
            panic!("атлас текстур блоков не загружается ({rc})");
        }
    });
}

pub(crate) struct Collected {
    pub packed: Vec<u8>,
    pub columns: u64,
    pub blocks: u64,
}

pub(crate) fn collect(
    world: &Path,
    min_x: i32,
    min_z: i32,
    max_x: i32,
    max_z: i32,
    step: i32,
    top_only: bool,
) -> Result<Collected, String> {
    ensure_init();
    let world_dir = CString::new(world.to_string_lossy().as_bytes())
        .map_err(|_| "путь мира повреждён".to_owned())?;
    let mut buf: *mut u8 = std::ptr::null_mut();
    let mut len: c_ulonglong = 0;
    let mut columns: c_ulonglong = 0;
    let mut blocks: c_ulonglong = 0;
    let mut err = [0 as c_char; 256];
    let rc = unsafe {
        wp_collect(
            world_dir.as_ptr(),
            min_x,
            min_z,
            max_x,
            max_z,
            step,
            top_only as c_int,
            workers(),
            &mut buf,
            &mut len,
            &mut columns,
            &mut blocks,
            err.as_mut_ptr(),
            256,
        )
    };
    if rc != 0 {
        return Err(err_text(&err));
    }
    let packed = unsafe { std::slice::from_raw_parts(buf, len as usize) }.to_vec();
    unsafe { wp_free(buf as *mut c_void) };
    Ok(Collected {
        packed,
        columns,
        blocks,
    })
}

pub(crate) fn render(
    iso: bool,
    packed: &[u8],
    step: i32,
    spawn_x: i32,
    spawn_z: i32,
    win_x0: i32,
    win_z0: i32,
    win_w: i32,
    block_px: i32,
) -> Result<Rendered, String> {
    ensure_init();
    let keep = |value: i32| if iso { 0 } else { value };
    let mut out = WpRenderedOut {
        rgba: std::ptr::null_mut(),
        rgba_len: 0,
        width: 0,
        height: 0,
        has_focus: 0,
        fx0: 0,
        fy0: 0,
        fx1: 0,
        fy1: 0,
        has_spawn: 0,
        spawn_x: 0,
        spawn_y: 0,
        top_faces: 0,
        side_faces: 0,
    };
    let mut err = [0 as c_char; 256];
    let rc = unsafe {
        wp_render(
            iso as c_int,
            packed.as_ptr(),
            packed.len() as c_ulonglong,
            step,
            keep(spawn_x),
            keep(spawn_z),
            keep(win_x0),
            keep(win_z0),
            keep(win_w),
            keep(block_px),
            &mut out,
            err.as_mut_ptr(),
            256,
        )
    };
    if rc != 0 {
        return Err(err_text(&err));
    }
    let buf = unsafe { std::slice::from_raw_parts(out.rgba, out.rgba_len as usize) }.to_vec();
    unsafe { wp_free(out.rgba as *mut c_void) };
    Ok(Rendered {
        buf,
        width: out.width,
        height: out.height,
        focus: (out.has_focus != 0).then(|| (out.fx0, out.fy0, out.fx1, out.fy1)),
        spawn_px: (out.has_spawn != 0).then(|| (out.spawn_x, out.spawn_y)),
        top_faces: out.top_faces as usize,
        side_faces: out.side_faces as usize,
    })
}

pub(crate) fn encode_png(width: u32, height: u32, data: &[u8]) -> Result<Vec<u8>, String> {
    let mut out: *mut u8 = std::ptr::null_mut();
    let mut out_len: c_ulonglong = 0;
    let mut err = [0 as c_char; 256];
    let rc = unsafe {
        wp_encode_png(
            data.as_ptr(),
            width,
            height,
            &mut out,
            &mut out_len,
            err.as_mut_ptr(),
            256,
        )
    };
    if rc != 0 {
        return Err(err_text(&err));
    }
    let bytes = unsafe { std::slice::from_raw_parts(out, out_len as usize) }.to_vec();
    unsafe { wp_free(out as *mut c_void) };
    Ok(bytes)
}
