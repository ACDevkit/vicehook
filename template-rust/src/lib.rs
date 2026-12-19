//! A ViceHook plugin in Rust: F7 puts a Banshee 5 m in front of you.
use vicehook::natives::{ENTITY, PLAYER};
use vicehook::Vector3;

const F7: u32 = 0x76;

vicehook::plugin!(main);

fn main() {
    vicehook::log("my-plugin (Rust): started, F7 for a Banshee");
    loop {
        if vicehook::key_pressed(F7) {
            let me = PLAYER::PLAYER_PED_ID();
            let at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, Vector3::new(0.0, 5.0, 0.0));
            match vicehook::spawn_vehicle("banshee", at, ENTITY::GET_ENTITY_HEADING(me)) {
                Some(car) => {
                    let p = ENTITY::GET_ENTITY_COORDS(car, false);
                    let (x, y, z) = (p.x, p.y, p.z);
                    vicehook::notify("Here's a Banshee");
                    vicehook::log(&format!(
                        "my-plugin (Rust): a banshee at {x:.1} {y:.1} {z:.1}, it exists: {}",
                        ENTITY::DOES_ENTITY_EXIST(car)
                    ));
                }
                None => vicehook::notify("No car: see ViceHook.log"),
            }
        }
        vicehook::wait(0);
    }
}
