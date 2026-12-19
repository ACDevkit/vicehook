//! ViceHook plugins in Rust. Two layers:
//! - [`sys`]: every export of ViceHook.dll as main.h declares it, generated from sdk/abi/exports.txt (unsafe);
//! - the rest: [`plugin!`] for the entry point, [`natives`] (every native, typed, generated from natives.h),
//!   [`wait`], [`log`], [`notify`], [`spawn_vehicle`], [`model_key`] and the keys.
//!
//! ```ignore
//! vicehook::plugin!(main);
//! fn main() {
//!     loop {
//!         if vicehook::key_pressed(0x76) { vicehook::notify("F7"); }
//!         vicehook::wait(0);
//!     }
//! }
//! ```
//! ViceHook.dll is linked by name (raw-dylib): no import library is needed.
#![allow(clippy::missing_safety_doc)]

pub mod natives;
pub mod sys;
pub mod types;
pub use types::*;

use std::ffi::CString;
use std::sync::atomic::{AtomicBool, Ordering};

/// One argument of a native: its cells, in order.
pub trait Arg {
    fn push(&self);
}
fn push_cell(c: u64) {
    unsafe { sys::nativePush64(c) }
}
impl Arg for i32 { fn push(&self) { push_cell(*self as u32 as u64) } }
impl Arg for u32 { fn push(&self) { push_cell(*self as u64) } }
impl Arg for u64 { fn push(&self) { push_cell(*self) } }
impl Arg for f32 { fn push(&self) { push_cell(self.to_bits() as u64) } }
impl Arg for bool { fn push(&self) { push_cell(*self as u64) } }
impl Arg for Entity { fn push(&self) { push_cell(self.a); push_cell(self.b) } }
impl Arg for Vector3 {
    fn push(&self) {
        push_cell(self.x.to_bits() as u64 | (self.y.to_bits() as u64) << 32);
        push_cell(self.z.to_bits() as u64);
    }
}

/// A native's result, from its result cells.
pub trait Ret {
    fn from_cells(c: &[u64; 2]) -> Self;
}
impl Ret for () { fn from_cells(_: &[u64; 2]) {} }
impl Ret for i32 { fn from_cells(c: &[u64; 2]) -> Self { c[0] as u32 as i32 } }
impl Ret for u32 { fn from_cells(c: &[u64; 2]) -> Self { c[0] as u32 } }
impl Ret for u64 { fn from_cells(c: &[u64; 2]) -> Self { c[0] } }
impl Ret for f32 { fn from_cells(c: &[u64; 2]) -> Self { f32::from_bits(c[0] as u32) } }
impl Ret for bool { fn from_cells(c: &[u64; 2]) -> Self { c[0] as u32 != 0 } }
impl Ret for Entity { fn from_cells(c: &[u64; 2]) -> Self { Entity { a: c[0], b: c[1] } } }
impl Ret for Vector3 {
    fn from_cells(c: &[u64; 2]) -> Self {
        Vector3::new(f32::from_bits(c[0] as u32), f32::from_bits((c[0] >> 32) as u32), f32::from_bits(c[1] as u32))
    }
}

/// Calls the native with this id. On a script's fiber only (the function [`plugin!`] runs, and what it calls).
pub unsafe fn invoke<R: Ret>(id: u64, args: &[&dyn Arg]) -> R {
    sys::nativeInit(id);
    for a in args {
        a.push();
    }
    let r = sys::nativeCall();
    R::from_cells(&[*r, *r.add(1)])
}

/// Gives the frame back to the game; the script goes on after at least `ms` milliseconds (0: the next frame).
pub fn wait(ms: u32) {
    unsafe { sys::scriptWait(ms) }
}
fn c(text: &str) -> CString {
    CString::new(text.replace('\0', " ")).unwrap_or_default()
}
/// A line in ViceHook.log.
pub fn log(text: &str) {
    unsafe { sys::logLine(c(text).as_ptr()) }
}
/// A message in the corner of the screen for a few seconds.
pub fn notify(text: &str) {
    unsafe { sys::showNotification(c(text).as_ptr()) }
}
/// Text on the overlay this frame: x, y in 0..1 of the window from the top left, size a share of its height.
pub fn draw_text(text: &str, x: f32, y: f32, size: f32, rgba: u32) {
    unsafe { sys::drawText(c(text).as_ptr(), x, y, size, rgba, 0) }
}

/// The game's 64-bit key of a model name: the low 64 bits of MurmurHash3 x64 128 (seed 0).
pub fn model_key(name: &str) -> u64 {
    let d = name.as_bytes();
    let (c1, c2) = (0x87c3_7b91_1142_53d5u64, 0x4cf5_ad43_2745_937fu64);
    let (mut h1, mut h2) = (0u64, 0u64);
    let blocks = d.len() / 16;
    for i in 0..blocks {
        let mut k1 = u64::from_le_bytes(d[i * 16..i * 16 + 8].try_into().unwrap());
        let mut k2 = u64::from_le_bytes(d[i * 16 + 8..i * 16 + 16].try_into().unwrap());
        k1 = k1.wrapping_mul(c1).rotate_left(31).wrapping_mul(c2);
        h1 ^= k1;
        h1 = h1.rotate_left(27).wrapping_add(h2).wrapping_mul(5).wrapping_add(0x52dc_e729);
        k2 = k2.wrapping_mul(c2).rotate_left(33).wrapping_mul(c1);
        h2 ^= k2;
        h2 = h2.rotate_left(31).wrapping_add(h1).wrapping_mul(5).wrapping_add(0x3849_5ab5);
    }
    let tail = &d[blocks * 16..];
    let (mut k1, mut k2) = (0u64, 0u64);
    for (i, b) in tail.iter().enumerate() {
        if i < 8 { k1 |= (*b as u64) << (8 * i) } else { k2 |= (*b as u64) << (8 * (i - 8)) }
    }
    if tail.len() > 8 {
        h2 ^= k2.wrapping_mul(c2).rotate_left(33).wrapping_mul(c1);
    }
    if !tail.is_empty() {
        h1 ^= k1.wrapping_mul(c1).rotate_left(31).wrapping_mul(c2);
    }
    let fmix = |mut k: u64| {
        k ^= k >> 33;
        k = k.wrapping_mul(0xff51_afd7_ed55_8ccd);
        k ^= k >> 33;
        k = k.wrapping_mul(0xc4ce_b9fe_1a85_ec53);
        k ^ (k >> 33)
    };
    h1 ^= d.len() as u64;
    h2 ^= d.len() as u64;
    h1 = h1.wrapping_add(h2);
    h2 = h2.wrapping_add(h1);
    h1 = fmix(h1);
    h2 = fmix(h2);
    h1.wrapping_add(h2)
}

/// A new vehicle, or None when the game refused it (ViceHook.log says why). It waits a few frames: from a script only.
pub fn spawn_vehicle(model: &str, at: Vector3, heading: f32) -> Option<Entity> {
    let mut out = Entity::default();
    (unsafe { sys::spawnVehicle(model_key(model), at, heading, &mut out) } != 0).then_some(out)
}

static DOWN: [AtomicBool; 256] = [const { AtomicBool::new(false) }; 256];
static PRESSED: [AtomicBool; 256] = [const { AtomicBool::new(false) }; 256];
#[doc(hidden)]
pub unsafe extern "C" fn on_key(vk: u32, _: u16, _: u8, _: BOOL, _: BOOL, was_down: BOOL, up: BOOL) {
    if let Some(k) = DOWN.get(vk as usize) {
        if up == 0 && was_down == 0 {
            PRESSED[vk as usize].store(true, Ordering::Relaxed);
        }
        k.store(up == 0, Ordering::Relaxed);
    }
}
/// True while the key (a virtual-key code: 0x76 is F7) is held.
pub fn key_down(vk: u32) -> bool {
    DOWN.get(vk as usize).is_some_and(|k| k.load(Ordering::Relaxed))
}
/// True once for each press of the key: the first call after it went down.
pub fn key_pressed(vk: u32) -> bool {
    PRESSED.get(vk as usize).is_some_and(|k| k.swap(false, Ordering::Relaxed))
}

#[doc(hidden)]
pub fn run_script(main: fn()) {
    if std::panic::catch_unwind(main).is_err() {
        log("Rust plugin: its script panicked and stopped");
    }
    loop {
        wait(1000); // a script must not return (main.h)
    }
}

/// The plugin's entry point: `vicehook::plugin!(main);` registers `fn main()` as its script (it runs on the game's
/// script fiber, natives work there) and the keys for [`key_down`] and [`key_pressed`].
#[macro_export]
macro_rules! plugin {
    ($main:path) => {
        unsafe extern "C" fn __vicehook_script() {
            $crate::run_script($main);
        }
        #[no_mangle]
        pub unsafe extern "system" fn DllMain(module: $crate::HMODULE, reason: u32, _: *mut core::ffi::c_void) -> i32 {
            match reason {
                1 => {
                    $crate::sys::scriptRegister(module, Some(__vicehook_script));
                    $crate::sys::keyboardHandlerRegister(Some($crate::on_key));
                }
                0 => {
                    $crate::sys::keyboardHandlerUnregister(Some($crate::on_key));
                    $crate::sys::scriptUnregister(module);
                }
                _ => {}
            }
            1
        }
    };
}

#[cfg(test)]
mod tests {
    #[test]
    fn model_keys_are_the_games() {
        // From menu/spawnlist.h (tools/spawnlist.py): the keys the spawn lists use.
        assert_eq!(super::model_key("banshee"), 0x4892_BE1F_9E76_DE37);
        assert_eq!(super::model_key("ambulance"), 0x3B06_70BE_A710_2573);
        assert_eq!(super::model_key("prop_am_gurney_01a"), 0x69A9_0EE1_8852_48A2);
    }
}
