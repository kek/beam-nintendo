# Runs the Elixir demo's Elixir under a real AtomVM 0.6.6, on the host.
#
# The Erlang half of this suite (test/avm/avm_smoke.erl) proves the language
# features the Erlang demo needs. This one has a second job on top of that: an
# Elixir module is only as portable as the exavmlib subset it happens to call,
# and elixirc will happily emit a call to something AtomVM's standard library
# does not have. That failure is an error:undef at runtime -- invisible to the
# cross-compiler, and on a 3DS visible only to whoever is holding it. Running
# the real .beam against the real exavmlib is the only cheap way to see it.
#
# This is AtomVM's generic_unix platform: no :ctr NIFs, 64-bit rather than
# 32-bit terms. Nothing here says anything about the screen.
#
# Run with tools/test_avm.sh.
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
defmodule ExSmoke do
  import Bitwise

  @key_a 1
  @key_dup 64
  @key_cpad_up 0x40000000
  @key_cpad_right 0x10000000
  @key_cpad_down 0x80000000

  def start do
    checks =
      keys_checks() ++ elixir_checks() ++ demo_checks() ++ touch_checks() ++ sprite_checks()
    failures = for {:fail, _, _, _} = f <- checks, do: f

    Enum.each(failures, fn {:fail, what, got, want} ->
      IO.puts("FAIL #{what}: got #{inspect(got)}, want #{inspect(want)}")
    end)

    case failures do
      [] ->
        IO.puts("AVM-EX-OK: #{length(checks)} checks passed")
        :ok

      _ ->
        IO.puts("AVM-EX-FAILED: #{length(failures)} of #{length(checks)} checks")
        :error
    end
  end

  defp expect(what, got, want) do
    if got === want, do: {:ok, what}, else: {:fail, what, got, want}
  end

  # The demo masks keys_held/0 with &&&, and those masks run past 2^27.
  defp keys_checks do
    held = @key_cpad_down ||| @key_cpad_right ||| @key_a

    [
      expect("cpad down bit survives band", held &&& @key_cpad_down, @key_cpad_down),
      expect("cpad right bit survives band", held &&& @key_cpad_right, @key_cpad_right),
      expect("button bit survives band", held &&& @key_a, @key_a),
      expect("unset button reads zero", held &&& @key_dup, 0),
      expect("bit 31 is positive", @key_cpad_down > 0, true),
      expect("bit 31 value", @key_cpad_down, 2_147_483_648),
      expect("every key at once", 0xFFFFFFFF &&& @key_cpad_down, @key_cpad_down)
    ]
  end

  # The Elixir the demo leans on, each piece resolved out of exavmlib rather
  # than out of the host's standard library.
  defp elixir_checks do
    [
      # Interpolation is String.Chars, and the result is what draw_text/5 gets.
      expect("interpolate integers", "square #{12}, #{-34}", "square 12, -34"),
      expect("interpolate a large key mask", "#{@key_cpad_down}", "2147483648"),
      expect("interpolated label is a binary", is_binary("cpad #{0}, #{0}"), true),
      # draw_text/5 also takes an iolist, which is how cpad_dirs/1 arrives.
      expect("iodata flattens", IO.iodata_to_binary(["held ", ["up ", "left "]]), "held up left "),
      expect("comprehension filters", for(n <- [1, 2, 3], rem(n, 2) == 1, do: n), [1, 3]),
      expect("div truncates", div(544, 136), 4),
      # Float literals reach the VM: draw_text/5 is called with 0.5 and 0.4.
      expect("float literal is a float", is_float(0.5), true),
      expect("float arithmetic", 0.5 * 2, 1.0),
      expect("enum map", Enum.map([1, 2], fn n -> n * 2 end), [2, 4])
    ]
  end

  # The Elixir demo's own maths, executed by AtomVM rather than by OTP. The port
  # has to agree with apps/demo/demo.erl, Y inversion included.
  defp demo_checks do
    [
      expect("axis at full deflection", DemoEx.axis(156), 4),
      expect("axis inside deadzone", DemoEx.axis(10), 0),
      expect("axis negative", DemoEx.axis(-156), -4),
      expect("axis just past deadzone still moves", DemoEx.axis(21), 1),
      expect("axis over-deflection is capped", DemoEx.axis(200), 4),
      expect("pad up moves up the screen", DemoEx.move(100, 100, 0, {0, 156}, :none), {100, 96}),
      expect(
        "pad down moves down the screen",
        DemoEx.move(100, 100, 0, {0, -156}, :none),
        {100, 104}
      ),
      expect("pad right moves right", DemoEx.move(100, 100, 0, {156, 0}, :none), {104, 100}),
      expect("d-pad still works", DemoEx.move(100, 100, @key_dup, {0, 0}, :none), {100, 97}),
      expect(
        "stick overrides an opposing d-pad",
        DemoEx.move(100, 100, 32, {156, 0}, :none),
        {104, 100}
      ),
      expect("clamped at the top edge", DemoEx.move(0, 0, @key_dup, {0, 0}, :none), {0, 0}),
      expect(
        "clamped at the bottom right",
        DemoEx.move(376, 216, 0, {156, -156}, :none),
        {376, 216}
      ),
      expect(
        "cpad_dirs on a big mask",
        IO.iodata_to_binary(DemoEx.cpad_dirs(@key_cpad_down ||| @key_cpad_right)),
        "down right "
      ),
      expect("cpad_dirs single", IO.iodata_to_binary(DemoEx.cpad_dirs(@key_cpad_up)), "up "),
      expect("cpad_dirs at rest", IO.iodata_to_binary(DemoEx.cpad_dirs(0)), "-"),
      expect("d-pad up is not a cpad direction", IO.iodata_to_binary(DemoEx.cpad_dirs(@key_dup)), "-")
    ]
  end

  # :ctr.touch/0 returns `{x, y} | :none`, so the Elixir demo's hot loop
  # dispatches every frame on a two-clause head mixing a tuple pattern with an
  # atom, and interpolates the result into the HUD line. Both go through
  # exavmlib rather than the host's standard library here.
  defp touch_checks do
    [
      expect("touch maps the screen centre", DemoEx.touch_pos({160, 120}), {188, 108}),
      expect("touch x is stretched by 400/320", DemoEx.touch_pos({256, 120}), {308, 108}),
      expect("touch y is not scaled", DemoEx.touch_pos({160, 60}), {188, 48}),
      expect("touch clamps at the far corner", DemoEx.touch_pos({319, 239}), {376, 216}),
      # Clause selection: the atom :none must not match the tuple head.
      expect("no touch falls through to the stick",
        DemoEx.move(100, 100, 0, {156, 0}, :none), {104, 100}),
      expect("a touch overrides the stick",
        DemoEx.move(100, 100, 0, {-156, 0}, {160, 120}), {188, 108}),
      expect("a touch overrides the d-pad",
        DemoEx.move(100, 100, @key_dup, {0, 0}, {160, 120}), {188, 108}),
      # A touch at the origin is a touch, not an absence of one.
      expect("touch at (0, 0) moves the square",
        DemoEx.move(100, 100, 0, {0, 0}, {0, 0}), {0, 0}),
      # The HUD line, built the way render/5 builds it: interpolation of the
      # label into a binary is String.Chars out of exavmlib.
      expect("touch label", DemoEx.touch_label({12, 34}), "12, 34"),
      expect("touch label at rest", DemoEx.touch_label(:none), "-"),
      expect("touch label interpolates into the HUD line",
        "touch #{DemoEx.touch_label({160, 120})}", "touch 160, 120"),
      expect("touch label at rest interpolates",
        "touch #{DemoEx.touch_label(:none)}", "touch -")
    ]
  end

  # The sprite maths and the sheet-handle dispatch, run by AtomVM, matching
  # avm_smoke.erl's sprite_checks/0.
  #
  # There are no :ctr NIFs here, so nothing is loaded and nothing is drawn. What
  # this exercises is what the demo asks the VM for every frame once a sheet is
  # in play: a clause head selecting on :none versus an integer handle, div of a
  # *negative* number (how the 32px sprite is centred on the 24px square), and
  # the module attribute holding the RomFS path surviving as a binary the NIF
  # can fold as chardata.
  defp sprite_checks do
    sheet = 16

    [
      expect("sprite centred on the square", DemoEx.sprite_pos({100, 100}), {96, 96}),
      expect("negative offset does not go off the left edge", DemoEx.sprite_pos({0, 0}), {0, 0}),
      expect("sprite clamped at the far corner", DemoEx.sprite_pos({376, 216}), {368, 208}),
      expect("sprite clamped on x alone", DemoEx.sprite_pos({376, 100}), {368, 96}),
      # div/2 of a negative number, isolated from the clamps around it.
      expect("div of a negative rounds toward zero", div(24 - 32, 2), -4),
      expect("no keys picks the first sprite", DemoEx.sprite_index(0), 0),
      expect("A picks the second sprite", DemoEx.sprite_index(1), 1),
      # &&& against a mask well past 2^27 must not be read as the A bit.
      expect("cpad down is not A", DemoEx.sprite_index(@key_cpad_down), 0),
      # Clause selection on an atom versus an integer, which is how the demo
      # decides between a sprite and the fallback square each frame.
      expect("no sheet label", IO.iodata_to_binary(DemoEx.sheet_label(:none, 0)), "missing"),
      expect("sheet label", IO.iodata_to_binary(DemoEx.sheet_label(sheet, 0)), "diamond (hold A)"),
      expect("sheet label with A", IO.iodata_to_binary(DemoEx.sheet_label(sheet, 1)), "ring"),
      # The path :ctr.load_spritesheet/1 is called with is an Elixir string;
      # the NIF takes it as chardata, so it has to arrive as a binary.
      expect("the sheet path is a binary", is_binary("romfs:/sprites.t3x"), true),
      expect("the sheet path survives iodata folding",
        IO.iodata_to_binary(["romfs:/", "sprites.t3x"]), "romfs:/sprites.t3x"),
      expect("a handle is an integer", is_integer(sheet), true)
    ]
  end
end
