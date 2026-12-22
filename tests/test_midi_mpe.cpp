// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include <pmo/midi_mpe.h>

namespace {

void select_rpn(pmo::MidiMpeState& state, int channel, int msb, int lsb) {
  state.handle_control_change(channel, 101, msb);
  state.handle_control_change(channel, 100, lsb);
}

void select_nrpn(pmo::MidiMpeState& state, int channel, int msb, int lsb) {
  state.handle_control_change(channel, 99, msb);
  state.handle_control_change(channel, 98, lsb);
}

}

TEST_CASE("midi_mpe: channels start with no RPN selected and ignore NRPN or 127/127") {
  pmo::MidiMpeState state;
  state.reset(false);
  CHECK(state.bend_range(0) == 2.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.0);
  state.handle_control_change(0, 38, 0);
  state.handle_control_change(0, 6, 0);
  CHECK(state.bend_range(0) == 2.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.0);

  state.reset(false);
  select_nrpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 0);
  state.handle_control_change(0, 38, 0);
  CHECK(state.bend_range(0) == 2.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.0);

  state.reset(false);
  select_nrpn(state, 0, 64, 64);
  state.handle_control_change(0, 6, 64);
  CHECK(state.bend_range(0) == 2.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.0);

  state.reset(false);
  select_rpn(state, 0, 127, 127);
  state.handle_control_change(0, 6, 12);
  state.handle_control_change(0, 38, 50);
  CHECK(state.bend_range(0) == 2.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.0);

  state.reset(false);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 12);
  CHECK(state.bend_range(0) == 12.0);
  select_rpn(state, 0, 127, 127);
  state.handle_control_change(0, 6, 0);
  state.handle_control_change(0, 38, 0);
  CHECK(state.bend_range(0) == 12.0);
}

TEST_CASE("midi_mpe: data entry is per RPN, CC6 clears LSB and CC38 keeps MSB") {
  pmo::MidiMpeState state;
  state.reset(false);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 38, 50);
  CHECK(state.bend_range(0) == 2.5);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.5);

  state.reset(false);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 7);
  state.handle_control_change(0, 38, 50);
  CHECK(state.bend_range(0) == 7.5);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -7.5);
  state.handle_control_change(0, 6, 12);
  CHECK(state.bend_range(0) == 12.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -12.0);

  state.reset(false);
  select_rpn(state, 0, 0, 1);
  state.handle_control_change(0, 6, 64);
  state.handle_control_change(0, 38, 37);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 12);
  CHECK(state.bend_range(0) == 12.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -12.0);
  state.handle_control_change(0, 38, 25);
  CHECK(state.bend_range(0) == 12.25);
  select_rpn(state, 0, 0, 1);
  state.handle_control_change(0, 38, 40);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 38, 25);
  CHECK(state.bend_range(0) == 12.25);
}

TEST_CASE("midi_mpe: fresh RPN halves default to 127") {
  pmo::MidiMpeState state;
  state.reset(false);
  state.handle_control_change(0, 100, 0);
  state.handle_control_change(0, 6, 12);
  CHECK(state.bend_range(0) == 2.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.0);

  state.reset(false);
  state.handle_control_change(0, 101, 0);
  state.handle_control_change(0, 6, 12);
  CHECK(state.bend_range(0) == 2.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.0);

  state.handle_control_change(0, 101, 0);
  state.handle_control_change(0, 100, 0);
  state.handle_control_change(0, 6, 12);
  CHECK(state.bend_range(0) == 12.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -12.0);
}

TEST_CASE("midi_mpe: RPN 0 and RPN 1 keep separate data") {
  pmo::MidiMpeState state;
  state.reset(false);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 12);
  state.handle_control_change(0, 38, 50);
  CHECK(state.bend_range(0) == 12.5);
  select_rpn(state, 0, 0, 1);
  state.handle_control_change(0, 6, 64);
  state.handle_control_change(0, 38, 37);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 38, 50);
  CHECK(state.bend_range(0) == 12.5);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -12.5);
}

TEST_CASE("midi_mpe: RPN 0 broadcast stores data and updates present bends on other Members") {
  pmo::MidiMpeState state;
  state.reset(true);
  state.handle_pitch_bend(2, 0);
  CHECK(state.tuning(2) == -48.0);
  select_rpn(state, 1, 0, 0);
  state.handle_control_change(1, 6, 24);
  state.handle_control_change(1, 38, 50);
  CHECK(state.bend_range(2) == 24.5);
  CHECK(state.tuning(2) == -24.5);
  select_rpn(state, 2, 0, 0);
  state.handle_control_change(2, 38, 25);
  CHECK(state.bend_range(1) == 24.25);
  CHECK(state.bend_range(2) == 24.25);
  CHECK(state.tuning(2) == -24.25);
}

TEST_CASE("midi_mpe: RPN 0 on a Member applies to all Members of the zone") {
  pmo::MidiMpeState state;
  state.reset(true);
  CHECK(state.bend_range(0) == 2.0);
  CHECK(state.bend_range(1) == 48.0);
  CHECK(state.bend_range(2) == 48.0);
  select_rpn(state, 1, 0, 0);
  state.handle_control_change(1, 6, 24);
  CHECK(state.bend_range(0) == 2.0);
  CHECK(state.bend_range(1) == 24.0);
  CHECK(state.bend_range(2) == 24.0);
  CHECK(state.bend_range(15) == 24.0);
  state.handle_pitch_bend(2, 0);
  CHECK(state.tuning(2) == -24.0);
}

TEST_CASE("midi_mpe: RPN 6 resets all ranges and is accepted only from the Manager") {
  pmo::MidiMpeState state;
  state.reset(true);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 5);
  CHECK(state.bend_range(0) == 5.0);
  select_rpn(state, 1, 0, 0);
  state.handle_control_change(1, 6, 24);
  CHECK(state.bend_range(1) == 24.0);
  CHECK(state.bend_range(2) == 24.0);

  select_rpn(state, 1, 0, 6);
  state.handle_control_change(1, 6, 2);
  CHECK(state.member_channels() == 15);
  CHECK(state.bend_range(1) == 24.0);
  CHECK(state.bend_range(2) == 24.0);
  CHECK(state.is_member(3));

  select_rpn(state, 0, 0, 6);
  state.handle_control_change(0, 6, 2);
  CHECK(state.member_channels() == 2);
  CHECK(state.bend_range(0) == 2.0);
  CHECK(state.bend_range(1) == 48.0);
  CHECK(state.bend_range(2) == 48.0);
  CHECK(state.bend_range(3) == 2.0);
  CHECK(state.is_member(1));
  CHECK(state.is_member(2));
  CHECK_FALSE(state.is_member(3));
  state.handle_pitch_bend(1, 0);
  CHECK(state.tuning(1) == -48.0);
  state.handle_pitch_bend(2, 0);
  CHECK(state.tuning(2) == -48.0);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.0);
}

TEST_CASE("midi_mpe: RPN 6 requires MPE and data entry on CC 6") {
  pmo::MidiMpeState state;
  state.reset(false);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 12);
  CHECK(state.bend_range(0) == 12.0);
  select_rpn(state, 0, 0, 6);
  state.handle_control_change(0, 6, 2);
  CHECK(state.member_channels() == 15);
  CHECK(state.bend_range(0) == 12.0);
  CHECK(state.bend_range(1) == 2.0);

  state.reset(true);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 5);
  CHECK(state.bend_range(0) == 5.0);
  select_rpn(state, 1, 0, 0);
  state.handle_control_change(1, 6, 24);
  CHECK(state.bend_range(1) == 24.0);
  CHECK(state.bend_range(2) == 24.0);
  select_rpn(state, 0, 0, 6);
  state.handle_control_change(0, 38, 2);
  CHECK(state.member_channels() == 15);
  CHECK(state.bend_range(0) == 5.0);
  CHECK(state.bend_range(1) == 24.0);
  CHECK(state.bend_range(2) == 24.0);
}

TEST_CASE("midi_mpe: RPN 6 resets stored RPN 0 data") {
  pmo::MidiMpeState state;
  state.reset(true);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 5);
  state.handle_control_change(0, 38, 50);
  CHECK(state.bend_range(0) == 5.5);
  select_rpn(state, 1, 0, 0);
  state.handle_control_change(1, 6, 7);
  state.handle_control_change(1, 38, 25);
  CHECK(state.bend_range(1) == 7.25);
  CHECK(state.bend_range(2) == 7.25);
  CHECK(state.bend_range(3) == 7.25);
  select_rpn(state, 0, 0, 6);
  state.handle_control_change(0, 6, 2);
  CHECK(state.bend_range(0) == 2.0);
  CHECK(state.bend_range(1) == 48.0);
  CHECK(state.bend_range(2) == 48.0);
  CHECK(state.bend_range(3) == 2.0);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 38, 0);
  CHECK(state.bend_range(0) == 2.0);
  select_rpn(state, 1, 0, 0);
  state.handle_control_change(1, 38, 0);
  CHECK(state.bend_range(1) == 48.0);
  CHECK(state.bend_range(2) == 48.0);
  select_rpn(state, 2, 0, 0);
  state.handle_control_change(2, 38, 0);
  CHECK(state.bend_range(2) == 48.0);
  select_rpn(state, 3, 0, 0);
  state.handle_control_change(3, 38, 0);
  CHECK(state.bend_range(3) == 2.0);
}

TEST_CASE("midi_mpe: Manager bend is added only to Members") {
  pmo::MidiMpeState state;
  state.reset(true);
  select_rpn(state, 0, 0, 6);
  state.handle_control_change(0, 6, 2);
  state.handle_pitch_bend(0, 0);
  CHECK(state.tuning(0) == -2.0);
  CHECK(state.tuning(1) == -2.0);
  CHECK(state.tuning(2) == -2.0);
  CHECK(state.tuning(3) == 0.0);
  state.handle_pitch_bend(3, 0);
  CHECK(state.tuning(3) == -2.0);
  CHECK(state.tuning(1) == -2.0);
}

TEST_CASE("midi_mpe: enabling MPE resets ranges at that moment") {
  pmo::MidiMpeState state;
  state.reset(false);
  select_rpn(state, 0, 0, 0);
  state.handle_control_change(0, 6, 12);
  CHECK(state.bend_range(0) == 12.0);
  state.enable_mpe();
  CHECK(state.mpe_enabled());
  CHECK(state.bend_range(0) == 2.0);
  CHECK(state.bend_range(1) == 48.0);
  CHECK(state.bend_range(15) == 48.0);
  state.reset(false);
  CHECK_FALSE(state.mpe_enabled());
  CHECK(state.bend_range(1) == 2.0);
  CHECK(state.bend_range(0) == 2.0);
  state.handle_pitch_bend(0, 16383);
  CHECK(state.tuning(0) == doctest::Approx(2.0 * 8191.0 / 8192.0));
}
