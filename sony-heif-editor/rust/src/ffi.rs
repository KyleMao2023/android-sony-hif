use crate::{
    EditorDecodedImage, EditorHifInfo, decode_raw, decode_thumbnail_rgba8, is_heif_container,
    probe_bytes,
};
use std::cell::RefCell;
use std::ffi::{CString, c_char};
use std::panic::{AssertUnwindSafe, catch_unwind};

thread_local! {
    static LAST_ERROR: RefCell<CString> = RefCell::new(CString::new("").unwrap());
}

fn set_error(msg: impl Into<String>) {
    let clean = msg.into().replace('\0', " ");
    if let Ok(cs) = CString::new(clean) {
        LAST_ERROR.with(|cell| *cell.borrow_mut() = cs);
    }
}

fn ffi_try<T, F: FnOnce() -> Result<T, String>>(f: F) -> Option<T> {
    match catch_unwind(AssertUnwindSafe(f)) {
        Ok(Ok(v)) => Some(v),
        Ok(Err(e)) => {
            set_error(e);
            None
        }
        Err(_) => {
            set_error("rust panic");
            None
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_last_error() -> *const c_char {
    LAST_ERROR.with(|cell| cell.borrow().as_ptr())
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_is_heif(data: *const u8, len: usize) -> i32 {
    if data.is_null() || len == 0 {
        return 0;
    }
    let slice = unsafe { std::slice::from_raw_parts(data, len) };
    match catch_unwind(|| i32::from(is_heif_container(slice))) {
        Ok(v) => v,
        Err(_) => 0,
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_probe(
    data: *const u8,
    len: usize,
    out: *mut EditorHifInfo,
) -> i32 {
    if data.is_null() || out.is_null() || len == 0 {
        set_error("null probe argument");
        return 0;
    }
    let slice = unsafe { std::slice::from_raw_parts(data, len) };
    match ffi_try(|| probe_bytes(slice)) {
        Some(info) => {
            unsafe { *out = info };
            1
        }
        None => 0,
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_decode_thumb_rgba8(
    data: *const u8,
    len: usize,
    out_w: *mut u32,
    out_h: *mut u32,
    out_buf: *mut *mut u8,
    out_len: *mut usize,
) -> i32 {
    if data.is_null() || out_w.is_null() || out_h.is_null() || out_buf.is_null() || out_len.is_null() {
        set_error("null thumbnail argument");
        return 0;
    }
    let slice = unsafe { std::slice::from_raw_parts(data, len) };
    match ffi_try(|| decode_thumbnail_rgba8(slice)) {
        Some(Some((w, h, mut buf))) => {
            let n = buf.len();
            let ptr = buf.as_mut_ptr();
            std::mem::forget(buf);
            unsafe {
                *out_w = w;
                *out_h = h;
                *out_buf = ptr;
                *out_len = n;
            }
            1
        }
        Some(None) => 0,
        None => 0,
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_free_buf(buf: *mut u8, len: usize) {
    if !buf.is_null() && len > 0 {
        unsafe {
            drop(Vec::from_raw_parts(buf, len, len));
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_decode_raw(
    data: *const u8,
    len: usize,
) -> *mut EditorDecodedImage {
    if data.is_null() || len == 0 {
        set_error("null decode input");
        return std::ptr::null_mut();
    }
    let slice = unsafe { std::slice::from_raw_parts(data, len) };
    match ffi_try(|| decode_raw(slice)) {
        Some(decoded) => Box::into_raw(Box::new(decoded)),
        None => std::ptr::null_mut(),
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_get_info(
    handle: *const EditorDecodedImage,
    out: *mut EditorHifInfo,
) -> i32 {
    if handle.is_null() || out.is_null() {
        set_error("null handle");
        return 0;
    }
    unsafe {
        *out = (*handle).info;
    }
    1
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_get_exif(
    handle: *const EditorDecodedImage,
    out_ptr: *mut *const u8,
    out_len: *mut usize,
) -> i32 {
    if handle.is_null() || out_ptr.is_null() || out_len.is_null() {
        return 0;
    }
    let decoded = unsafe { &*handle };
    if decoded.exif_tiff.is_empty() {
        unsafe {
            *out_ptr = std::ptr::null();
            *out_len = 0;
        }
        return 0;
    }
    unsafe {
        *out_ptr = decoded.exif_tiff.as_ptr();
        *out_len = decoded.exif_tiff.len();
    }
    1
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_build_proxy_f16(
    handle: *const EditorDecodedImage,
    max_long_edge: u32,
    out_w: *mut u32,
    out_h: *mut u32,
    out_buf: *mut *mut u16,
    out_u16_len: *mut usize,
) -> i32 {
    if handle.is_null()
        || out_w.is_null()
        || out_h.is_null()
        || out_buf.is_null()
        || out_u16_len.is_null()
    {
        set_error("null proxy argument");
        return 0;
    }
    let decoded = unsafe { &*handle };
    match ffi_try(|| Ok(decoded.build_linear_p3_proxy_f16(max_long_edge))) {
        Some((w, h, mut buf)) => {
            let n = buf.len();
            let ptr = buf.as_mut_ptr();
            std::mem::forget(buf);
            unsafe {
                *out_w = w;
                *out_h = h;
                *out_buf = ptr;
                *out_u16_len = n;
            }
            1
        }
        None => 0,
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_free_u16_buf(buf: *mut u16, len: usize) {
    if !buf.is_null() && len > 0 {
        unsafe {
            drop(Vec::from_raw_parts(buf, len, len));
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_extract_roi_f16(
    handle: *const EditorDecodedImage,
    x: u32,
    y: u32,
    w: u32,
    h: u32,
    out_buf: *mut u16,
    out_u16_len: usize,
) -> i32 {
    if handle.is_null() || out_buf.is_null() || out_u16_len == 0 {
        set_error("null ROI argument");
        return 0;
    }
    let decoded = unsafe { &*handle };
    let out_slice = unsafe { std::slice::from_raw_parts_mut(out_buf, out_u16_len) };
    match ffi_try(|| decoded.extract_linear_p3_roi_f16(x, y, w, h, out_slice)) {
        Some(()) => 1,
        None => 0,
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn editor_hif_free(handle: *mut EditorDecodedImage) {
    if !handle.is_null() {
        unsafe {
            drop(Box::from_raw(handle));
        }
    }
}
