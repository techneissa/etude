// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/keyboard.hpp"

#include <array>

namespace etude {

namespace {

// A keyboard goes in only with a sourced key count and either a sourced USB id or a model name
// that the device itself reports (a port or product name). Its range is the one a maker prints,
// else the standard range for its key count (kRange88, 76, 61, 49, 25: the standard ends are
// checked against the printed ranges of 61 and 88 key models); a keyboard set an octave off is
// caught by the octave-shift offer. Left out: an id that several models with different key counts
// share, an id or name that names no model, a model with no key count, a model whose name no
// source shows a device reporting.
//
// One entry per USB id. A name pattern names one model and no other (a pattern that is also the
// start of another model's name is left out: the USB id still matches). Sources: "usb.ids" is the
// Linux USB id list (linux-usb.org/usb.ids), which also supplies the model name the keyboard
// reports; a key count "from the name" is the count in the model's own name. The last field is
// false for a controller, which makes no sound of its own.
constexpr std::array kProfiles = {
    // 61 keys, 36..96: PSR-E383 Reference Manual, function 003. Yamaha's vendor id is 0499 and the
    // PSR-E383's product id is 1710: read from a real unit over USB, which names its MIDI port only
    // "Digital Keyboard MIDI 1", so the id is the only thing that identifies it. A name that
    // says "PSR-E383" still matches when no USB id is reported.
    KeyboardProfile{"Yamaha PSR-E383", kRange61, {0x0499, 0x1710}, {"PSR-E383"}},

    // Akai: usb.ids; 25 keys from the name (LPK25, MPK25). The MPK Mini and MPK Mini Mk II have 25
    // keys per akaipro.com/mpk-mini and the B&H listing of the Mk II.
    KeyboardProfile{"Akai LPK25", kRange25, {0x09e8, 0x0076}, {"LPK25"}, false},
    KeyboardProfile{"Akai MPK25", kRange25, {0x09e8, 0x0071}, {"MPK25"}, false},
    KeyboardProfile{
        "Akai MPK Mini", kRange25, {0x09e8, 0x007c}, {"MPK Mini MIDI Controller"}, false},
    KeyboardProfile{"Akai MPK Mini Mk II", kRange25, {0x09e8, 0x0045}, {"MPK Mini Mk II"}, false},

    // Korg K61P: usb.ids; 61 keys from the name and the zzounds listing "61-Key USB MIDI
    // Controller".
    KeyboardProfile{"Korg K61P", kRange61, {0x0944, 0x0f03}, {"K61P"}, false},

    // M-Audio: usb.ids; key counts from the name. Axiom 61 has two ids in usb.ids. The ProKeys 88
    // and 88sx are stage pianos with their own sounds (the ProKeys 88 user guide: "14 onboard
    // sounds"; the 88sx by its product type, a digital stage piano per the zzounds listing), so
    // they make sound; the other M-Audio entries are controllers.
    KeyboardProfile{"M-Audio Axiom 25", kRange25, {0x0763, 0x0198}, {"Axiom 25"}, false},
    KeyboardProfile{"M-Audio Axiom 49", kRange49, {0x0763, 0x0199}, {"Axiom 49"}, false},
    KeyboardProfile{"M-Audio Axiom 61", kRange61, {0x0763, 0x019a}, {"Axiom 61"}, false},
    KeyboardProfile{"M-Audio Axiom 61", kRange61, {0x0763, 0x202e}, {}, false},
    KeyboardProfile{"M-Audio KeyRig 25", kRange25, {0x0763, 0x0115}, {"KeyRig 25"}, false},
    KeyboardProfile{"M-Audio KeyRig 49", kRange49, {0x0763, 0x019b}, {"KeyRig 49"}, false},
    KeyboardProfile{
        "M-Audio Keystation 88es", kRange88, {0x0763, 0x0192}, {"Keystation 88es"}, false},
    KeyboardProfile{"M-Audio Oxygen 49", kRange49, {0x0763, 0x0196}, {"Oxygen 49"}, false},
    KeyboardProfile{"M-Audio Oxygen 61", kRange61, {0x0763, 0x0197}, {"Oxygen 61"}, false},
    KeyboardProfile{"M-Audio ProKeys 88", kRange88, {0x0763, 0x0193}, {"ProKeys 88"}},
    KeyboardProfile{"M-Audio ProKeys 88sx", kRange88, {0x0763, 0x0194}, {"ProKeys 88sx"}},

    // Nord Piano 4: usb.ids; 88 keys from the Adorama listing. The Nord Stage 2 id (0ffc:0021) is
    // one id for 88, 76 and 73 key models, so it is left out.
    KeyboardProfile{"Nord Piano 4", kRange88, {0x0ffc, 0x002a}, {"Nord Piano 4"}},

    // Novation: usb.ids; key counts from the name (every Launchkey 61 has 61 keys). The Launchkey
    // Mini MK3 has 25 mini keys per novationmusic.com/keys/launchkey-mini.
    KeyboardProfile{"Novation Impulse 25", kRange25, {0x1235, 0x0019}, {"Impulse 25"}, false},
    KeyboardProfile{"Novation Impulse 49", kRange49, {0x1235, 0x001a}, {"Impulse 49"}, false},
    KeyboardProfile{"Novation Impulse 61", kRange61, {0x1235, 0x001b}, {"Impulse 61"}, false},
    KeyboardProfile{"Novation Launchkey 61", kRange61, {0x1235, 0x0032}, {"Launchkey 61"}, false},
    KeyboardProfile{
        "Novation Launchkey Mini MK3", kRange25, {0x1235, 0x0102}, {"Launchkey Mini MK3"}, false},

    // Roland: usb.ids; key counts from the roland.com product pages. 0582:01ef is the
    // whole GO:KEYS family: 61 keys on the GO:KEYS 3 and the GO:KEYS 5 (roland.com product pages
    // and retailer listings).
    KeyboardProfile{"Roland GO:KEYS", kRange61, {0x0582, 0x01ef}, {"GO:KEYS"}},
    KeyboardProfile{"Roland JUNO-Gi", kRange61, {0x0582, 0x0123}, {"JUNO-Gi"}},
    KeyboardProfile{"Roland JUPITER-50", kRange76, {0x0582, 0x0154}, {"JUPITER-50"}},
    KeyboardProfile{"Roland JUPITER-80", kRange76, {0x0582, 0x013a}, {"JUPITER-80"}},

    // Swissonic EasyKey 61: usb.ids (vendor 07fc, Thomann) names it "EasyKeys61"; 61 keys from
    // the Thomann listing.
    KeyboardProfile{"Swissonic EasyKey 61", kRange61, {0x07fc, 0x1113}, {"EasyKeys61"}, false},
};

} // namespace

std::span<const KeyboardProfile> builtin_keyboard_profiles() { return kProfiles; }

} // namespace etude
