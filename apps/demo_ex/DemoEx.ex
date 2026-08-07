# The Erlang demo, in Elixir: move a textured sprite around the top screen and
# label it with text drawn on that same screen.
#
# This is apps/demo/demo.erl ported line for line, so what it demonstrates is
# not new behaviour but a new language reaching the same hardware -- the whole
# current :ctr API, including ctr:circle_pad/0, ctr:touch/0, ctr:draw_text/5 and
# the spritesheet NIFs, called from a compiled .ex against AtomVM's Elixir
# standard library (exavmlib).
#
# Two things are Elixir's rather than Erlang's and are here on purpose:
# string interpolation builds the HUD labels, and those labels reach
# ctr:draw_text/5 as binaries -- the NIF folds chardata, so an Elixir string
# needs no conversion. The spritesheet path is passed the same way.
#
#   Circle Pad    -> move the sprite (speed follows deflection)
#   D-pad         -> move the sprite (fixed speed)
#   bottom screen -> jump the sprite to the touched point (absolute; wins)
#   A             -> switch to the other sprite in the sheet
#   START         -> quit
#
# Build with:  tools/build.sh apps/demo_ex
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
defmodule DemoEx do
  # :ctr lives in the VM, not in this build, so the compiler cannot see it.
  @compile {:no_warn_undefined, :ctr}

  # &&& expands to :erlang.band/2 at compile time, so this costs no module.
  import Bitwise

  # libctru HID bitmasks (3ds/services/hid.h). The KEY_CPAD_* bits sit at 28-31
  # and only reach the app because keys_held/0 stopped masking to 0xFFFF.
  @key_a 1
  @key_start 8
  @key_dright 16
  @key_dleft 32
  @key_dup 64
  @key_ddown 128
  @key_cpad_right 0x10000000
  @key_cpad_left 0x20000000
  @key_cpad_up 0x40000000
  @key_cpad_down 0x80000000

  # Top screen is 400x240; the bottom (touch) screen is 320x240, so a touch has
  # to be stretched across the width but not the height.
  @top_w 400
  @top_h 240
  @bot_w 320
  @size 24
  @speed 3

  # The spritesheet tools/build.sh puts in RomFS, next to app.avm. The sprites
  # are 32x32, so they are drawn centred on the @size tracked position rather
  # than at it; the indices are the order assets/sprites.t3s lists the PNGs in.
  @sheet_path "romfs:/sprites.t3x"
  @sprite 32
  @sprite_diamond 0
  @sprite_ring 1

  # Circle Pad axes read roughly -156..156. The deadzone keeps a resting stick
  # from drifting; full deflection moves @cpad_speed pixels per frame.
  @cpad_max 156
  @cpad_deadzone 20
  @cpad_speed 4

  @bg 0x101828
  @fg 0x68B0D8
  @ink 0xF0F4F8
  @ink_dim 0x7C8AA0

  # The system font's glyphs are 30px tall at scale 1.0, a third of the screen.
  @text_scale 0.5
  @hint_scale 0.4
  @line_h 18

  def start do
    IO.puts("Circle Pad, D-pad or the touch screen moves the sprite. START = quit")
    sheet = load_sheet()
    logger = spawn(fn -> logger_loop() end)
    x0 = div(@top_w - @size, 2)
    y0 = div(@top_h - @size, 2)
    loop(x0, y0, sheet, logger)
  end

  # The sheet handle is an opaque integer minted by the platform layer, carried
  # through the loop like any other state. :none means the load failed and the
  # demo draws the old solid square instead -- worth doing, because a .3dsx built
  # before assets existed would otherwise just crash.
  defp load_sheet do
    case :ctr.load_spritesheet(@sheet_path) do
      {:ok, sheet} ->
        IO.puts("spritesheet #{@sheet_path} loaded: #{:ctr.sheet_count(sheet)} sprites")
        sheet

      {:error, reason} ->
        IO.puts("no spritesheet (#{inspect(reason)}) -- falling back to a solid square")
        :none
    end
  end

  defp loop(x, y, sheet, logger) do
    if :ctr.main_loop() do
      :ctr.scan_input()
      held = :ctr.keys_held()
      down = :ctr.keys_down()

      if (down &&& @key_start) != 0 do
        quit(sheet, logger)
      else
        # Analog values reflect the same scan_input as the bitmasks.
        pad = :ctr.circle_pad()
        touch = :ctr.touch()
        {x2, y2} = move(x, y, held, pad, touch)
        render(x2, y2, held, pad, touch, sheet)
        if {x2, y2} != {x, y}, do: send(logger, {:pos, x2, y2})
        loop(x2, y2, sheet, logger)
      end
    else
      quit(sheet, logger)
    end
  end

  # Hand the texture back before leaving. The platform layer would sweep it at
  # shutdown anyway, but freeing the handle the app owns is the honest thing to
  # do and exercises the other half of the lifetime.
  defp quit(sheet, logger) do
    free_sheet(sheet)
    send(logger, :stop)
  end

  defp free_sheet(:none), do: :ok
  defp free_sheet(sheet), do: :ctr.free_spritesheet(sheet)

  # Everything goes on the top screen, touch readout included: the bottom screen
  # is the one under the finger, and it is already the console's.
  defp render(x, y, held, {cx, cy}, touch, sheet) do
    :ctr.frame_begin(@bg)
    draw_player(x, y, held, sheet)
    # Interpolated strings are binaries; draw_text/5 takes them as chardata.
    :ctr.draw_text(8, 8, @text_scale, @ink, "sprite #{x}, #{y}")
    :ctr.draw_text(8, 8 + @line_h, @text_scale, @ink, "cpad #{cx}, #{cy}")
    :ctr.draw_text(8, 8 + 2 * @line_h, @text_scale, @ink, "touch #{touch_label(touch)}")
    # An iolist works just as well, and keeps cpad_dirs/1 allocation-free.
    :ctr.draw_text(8, 8 + 3 * @line_h, @text_scale, @ink_dim, ["held ", cpad_dirs(held)])
    :ctr.draw_text(8, 8 + 4 * @line_h, @text_scale, @ink_dim, ["sheet ", sheet_label(sheet, held)])

    :ctr.draw_text(8, @top_h - 20, @hint_scale, @ink_dim,
      "Circle Pad, D-pad or touch to move, A to swap sprite, START to quit")

    :ctr.frame_end()
  end

  # The moving thing: a textured sprite from the sheet, or the solid square the
  # demo drew before sprites existed when the sheet is missing. The position is
  # recomputed every frame from the same {x, y} the input produced, which is what
  # "sprite position can be updated per frame" means here.
  defp draw_player(x, y, _held, :none) do
    :ctr.draw_rect(x, y, @size, @size, @fg)
  end

  defp draw_player(x, y, held, sheet) do
    {sx, sy} = sprite_pos({x, y})
    :ctr.draw_sprite(sheet, sprite_index(held), sx, sy)
  end

  # The pure functions below are public so the smoke test can call them; the
  # Erlang demo hides its equivalents behind -ifdef(TEST), which Elixir has no
  # counterpart for. They touch no NIFs.

  # The digital Circle Pad directions libctru derives from the stick. Printing
  # them shows the widened key bitmask arriving intact, next to the analog pair.
  # Returns iodata, like the Erlang demo's cpad_dirs/1.
  def cpad_dirs(keys) do
    names = [
      {@key_cpad_up, "up "},
      {@key_cpad_down, "down "},
      {@key_cpad_left, "left "},
      {@key_cpad_right, "right "}
    ]

    case for {mask, name} <- names, (keys &&& mask) != 0, do: name do
      [] -> "-"
      dirs -> dirs
    end
  end

  # The touch readout, in the bottom screen's own coordinates -- what
  # :ctr.touch/0 returned, not where the square ended up.
  def touch_label(:none), do: "-"
  def touch_label({tx, ty}), do: "#{tx}, #{ty}"

  # The tracked position is the @size square's top-left corner, but the sprites
  # are @sprite across, so centre one on the other and keep the whole sprite on
  # screen -- otherwise a square clamped to the right edge would hang the sprite
  # off it. Returns the sprite's top-left corner, which is what
  # :ctr.draw_sprite/4 takes.
  def sprite_pos({x, y}) do
    offset = div(@size - @sprite, 2)

    {clamp(x + offset, 0, @top_w - @sprite), clamp(y + offset, 0, @top_h - @sprite)}
  end

  # Which sprite of the sheet to draw. Holding A picks the second one; two
  # visibly different sprites are how the Index argument is shown to matter on a
  # screen no test here can read.
  def sprite_index(keys) do
    if (keys &&& @key_a) != 0, do: @sprite_ring, else: @sprite_diamond
  end

  # The HUD's sheet line.
  def sheet_label(:none, _keys), do: "missing"

  def sheet_label(_sheet, keys) do
    case sprite_index(keys) do
      @sprite_ring -> "ring"
      @sprite_diamond -> "diamond (hold A)"
    end
  end

  # A point on the 320x240 bottom screen -> the top-left corner of the square on
  # the 400x240 top screen. The widths differ, so x is scaled and y is not; the
  # square is then centred on the finger, and clamped so a touch at the very
  # edge still leaves it fully on screen.
  def touch_pos({tx, ty}) do
    {clamp(div(tx * @top_w, @bot_w) - div(@size, 2), 0, @top_w - @size),
     clamp(ty - div(@size, 2), 0, @top_h - @size)}
  end

  # Touch beats everything: it names a place rather than a direction, so there is
  # nothing sensible to blend it with. Otherwise the Circle Pad wins whenever it
  # is out of its deadzone, and failing that the D-pad.
  def move(_x, _y, _keys, _pad, {tx, ty}), do: touch_pos({tx, ty})

  def move(x, y, keys, {cx, cy}, :none) do
    # The pad's Y axis is positive upwards, the screen's is positive downwards.
    {dx, dy} =
      case {axis(cx), axis(-cy)} do
        {0, 0} ->
          {@speed * (dir(keys, @key_dright) - dir(keys, @key_dleft)),
           @speed * (dir(keys, @key_ddown) - dir(keys, @key_dup))}

        analog ->
          analog
      end

    {clamp(x + dx, 0, @top_w - @size), clamp(y + dy, 0, @top_h - @size)}
  end

  # One Circle Pad axis -> pixels per frame, at least 1 once past the deadzone so
  # a small deflection still moves.
  def axis(v) when v > @cpad_deadzone do
    clamp(div((v - @cpad_deadzone) * @cpad_speed, @cpad_max - @cpad_deadzone), 1, @cpad_speed)
  end

  def axis(v) when v < -@cpad_deadzone, do: -axis(-v)

  def axis(_v), do: 0

  defp dir(keys, mask) do
    if (keys &&& mask) != 0, do: 1, else: 0
  end

  defp clamp(v, lo, _hi) when v < lo, do: lo
  defp clamp(v, _lo, hi) when v > hi, do: hi
  defp clamp(v, _lo, _hi), do: v

  defp logger_loop do
    receive do
      {:pos, x, y} ->
        IO.puts("square at (#{x}, #{y})")
        logger_loop()

      :stop ->
        IO.puts("bye")
        :ok
    end
  end
end
