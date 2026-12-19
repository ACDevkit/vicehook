//! The value types of main.h and types.h. Entity and Vector3 are 16 bytes, two cells, as types.h asserts.
use core::ffi::c_void;

pub type BOOL = i32;
pub type HMODULE = *mut c_void;
/// keyboardHandlerRegister's handler: key, repeats, scan code, extended, Alt, was down before, is up now.
pub type KeyboardHandler = unsafe extern "C" fn(u32, u16, u8, BOOL, BOOL, BOOL, BOOL);

/// A script entity reference (ped, vehicle, object). All zero is none.
#[repr(C, packed)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Entity {
    pub a: u64,
    pub b: u64,
}
impl Entity {
    pub fn valid(&self) -> bool {
        let (a, b) = (self.a, self.b);
        a != 0 || b != 0
    }
}

/// A position or direction in metres; the fourth lane of the VM's vector is ignored.
#[repr(C, packed)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Vector3 {
    pub x: f32,
    pub y: f32,
    pub z: f32,
    pub w: f32,
}
impl Vector3 {
    pub const fn new(x: f32, y: f32, z: f32) -> Self {
        Self { x, y, z, w: 0.0 }
    }
}

const _: () = assert!(core::mem::size_of::<Entity>() == 16 && core::mem::size_of::<Vector3>() == 16);
