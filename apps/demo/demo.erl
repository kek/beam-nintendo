%% Graphics + input demo: move a textured sprite around the top screen and label
%% it with text drawn on that same screen.
%%
%% The sprite follows the Circle Pad's true analog deflection (ctr:circle_pad/0),
%% the D-pad, or a finger on the bottom screen (ctr:touch/0), and its coordinates
%% are drawn on the top screen with citro2d text (ctr:draw_text/5) rather than
%% printed to the bottom-screen console -- which is the point of the text NIFs,
%% and doubly so for touch: the console lives on the screen being touched, so a
%% readout there would sit under the finger. A separate logger process still
%% mirrors positions to that console, so the console keeps working alongside
%% citro2d text, and graphics + text + input + concurrency are all exercised at
%% once.
%%
%% The artwork comes from a tex3ds atlas built at build time from assets/*.png
%% and embedded in RomFS (tools/build.sh), loaded here with
%% ctr:load_spritesheet/1. When that fails -- an old .3dsx with no asset, say --
%% the demo falls back to the solid square it drew before, so a missing texture
%% degrades rather than crashes.
%%
%%   Circle Pad   -> move the sprite (speed follows deflection)
%%   D-pad        -> move the sprite (fixed speed)
%%   bottom screen-> jump the sprite to the touched point (absolute; wins)
%%   A            -> switch to the other sprite in the sheet
%%   START        -> quit
-module(demo).
-export([start/0]).

%% The movement maths is pure, so it is unit-tested on the host, where a stick
%% deflection or a touch can be made up. Compile with -DTEST; see
%% test/host/demo_tests.erl.
-ifdef(TEST).
-export([move/5, axis/1, cpad_dirs/1, touch_pos/1, touch_label/1]).
-export([sprite_pos/1, sprite_index/1, sheet_label/2]).
-endif.

%% libctru HID bitmasks (3ds/services/hid.h). The KEY_CPAD_* bits sit at 28-31
%% and only reach Erlang because keys_held/0 stopped masking to 0xFFFF.
-define(KEY_A, 1).
-define(KEY_START, 8).
-define(KEY_DRIGHT, 16).
-define(KEY_DLEFT, 32).
-define(KEY_DUP, 64).
-define(KEY_DDOWN, 128).
-define(KEY_CPAD_RIGHT, 16#10000000).
-define(KEY_CPAD_LEFT, 16#20000000).
-define(KEY_CPAD_UP, 16#40000000).
-define(KEY_CPAD_DOWN, 16#80000000).

%% Top screen is 400x240; the bottom (touch) screen is 320x240, so a touch has
%% to be stretched across the width but not the height.
-define(TOP_W, 400).
-define(TOP_H, 240).
-define(BOT_W, 320).
-define(SIZE, 24).
-define(SPEED, 3).

%% The spritesheet tools/build.sh puts in RomFS, next to app.avm. The sprites
%% are 32x32, so they are drawn centred on the ?SIZE tracked position rather
%% than at it; the indices are the order assets/sprites.t3s lists the PNGs in.
-define(SHEET_PATH, "romfs:/sprites.t3x").
-define(SPRITE, 32).
-define(SPRITE_DIAMOND, 0).
-define(SPRITE_RING, 1).

%% Circle Pad axes read roughly -156..156. The deadzone keeps a resting stick
%% from drifting; full deflection moves CPAD_SPEED pixels per frame.
-define(CPAD_MAX, 156).
-define(CPAD_DEADZONE, 20).
-define(CPAD_SPEED, 4).

-define(BG, 16#101828).
-define(FG, 16#68B0D8).
-define(INK, 16#F0F4F8).
-define(INK_DIM, 16#7C8AA0).

%% The system font's glyphs are 30px tall at scale 1.0, which is a third of the
%% screen; a HUD wants something smaller.
-define(TEXT_SCALE, 0.5).
-define(HINT_SCALE, 0.4).
-define(LINE_H, 18).

start() ->
    io:format("Circle Pad, D-pad or the touch screen moves the sprite. START = quit~n"),
    Sheet = load_sheet(),
    Logger = spawn(fun logger_loop/0),
    X0 = (?TOP_W - ?SIZE) div 2,
    Y0 = (?TOP_H - ?SIZE) div 2,
    loop(X0, Y0, Sheet, Logger).

%% The sheet handle is an opaque integer minted by the platform layer, carried
%% through the loop like any other state. `none' means the load failed and the
%% demo draws the old solid square instead -- worth doing, because a .3dsx built
%% before assets existed would otherwise just crash.
load_sheet() ->
    case ctr:load_spritesheet(?SHEET_PATH) of
        {ok, Sheet} ->
            io:format("spritesheet ~s loaded: ~p sprites~n", [?SHEET_PATH, ctr:sheet_count(Sheet)]),
            Sheet;
        {error, Reason} ->
            io:format("no spritesheet (~p) -- falling back to a solid square~n", [Reason]),
            none
    end.

loop(X, Y, Sheet, Logger) ->
    case ctr:main_loop() of
        false ->
            quit(Sheet, Logger);
        true ->
            ctr:scan_input(),
            Held = ctr:keys_held(),
            Down = ctr:keys_down(),
            case (Down band ?KEY_START) =/= 0 of
                true ->
                    quit(Sheet, Logger);
                false ->
                    %% Analog values reflect the same scan_input as the bitmasks.
                    Pad = ctr:circle_pad(),
                    Touch = ctr:touch(),
                    {X2, Y2} = move(X, Y, Held, Pad, Touch),
                    render(X2, Y2, Held, Pad, Touch, Sheet),
                    case {X2, Y2} =/= {X, Y} of
                        true -> Logger ! {pos, X2, Y2};
                        false -> ok
                    end,
                    loop(X2, Y2, Sheet, Logger)
            end
    end.

%% Hand the texture back before leaving. The platform layer would sweep it at
%% shutdown anyway, but freeing the handle the app owns is the honest thing to
%% do and exercises the other half of the lifetime.
quit(Sheet, Logger) ->
    free_sheet(Sheet),
    Logger ! stop.

free_sheet(none) ->
    ok;
free_sheet(Sheet) ->
    ctr:free_spritesheet(Sheet).

%% Everything goes on the top screen, touch readout included: the bottom screen
%% is the one under the finger, and it is already the console's.
render(X, Y, Held, {Cx, Cy}, Touch, Sheet) ->
    ctr:frame_begin(?BG),
    draw_player(X, Y, Held, Sheet),
    ctr:draw_text(8, 8, ?TEXT_SCALE, ?INK, io_lib:format("sprite ~p, ~p", [X, Y])),
    ctr:draw_text(8, 8 + ?LINE_H, ?TEXT_SCALE, ?INK,
        io_lib:format("cpad ~p, ~p", [Cx, Cy])),
    ctr:draw_text(8, 8 + 2 * ?LINE_H, ?TEXT_SCALE, ?INK,
        ["touch ", touch_label(Touch)]),
    ctr:draw_text(8, 8 + 3 * ?LINE_H, ?TEXT_SCALE, ?INK_DIM,
        ["held ", cpad_dirs(Held)]),
    ctr:draw_text(8, 8 + 4 * ?LINE_H, ?TEXT_SCALE, ?INK_DIM,
        ["sheet ", sheet_label(Sheet, Held)]),
    ctr:draw_text(8, ?TOP_H - 20, ?HINT_SCALE, ?INK_DIM,
        "Circle Pad, D-pad or touch to move, A to swap sprite, START to quit"),
    ctr:frame_end().

%% The moving thing: a textured sprite from the sheet, or the solid square the
%% demo drew before sprites existed when the sheet is missing. The position is
%% recomputed every frame from the same {X, Y} the input produced, which is what
%% "sprite position can be updated per frame" means here.
draw_player(X, Y, _Held, none) ->
    ctr:draw_rect(X, Y, ?SIZE, ?SIZE, ?FG);
draw_player(X, Y, Held, Sheet) ->
    {Sx, Sy} = sprite_pos({X, Y}),
    ctr:draw_sprite(Sheet, sprite_index(Held), Sx, Sy).

%% The tracked position is the ?SIZE square's top-left corner, but the sprites
%% are ?SPRITE across, so centre one on the other and keep the whole sprite on
%% screen -- otherwise a square clamped to the right edge would hang the sprite
%% off it. Returns the sprite's top-left corner, which is what
%% ctr:draw_sprite/4 takes.
sprite_pos({X, Y}) ->
    Offset = (?SIZE - ?SPRITE) div 2,
    {clamp(X + Offset, 0, ?TOP_W - ?SPRITE), clamp(Y + Offset, 0, ?TOP_H - ?SPRITE)}.

%% Which sprite of the sheet to draw. Holding A picks the second one; two
%% visibly different sprites are how the Index argument is shown to matter on a
%% screen no test here can read.
sprite_index(Keys) ->
    case (Keys band ?KEY_A) =/= 0 of
        true -> ?SPRITE_RING;
        false -> ?SPRITE_DIAMOND
    end.

%% The HUD's sheet line. Returns iodata, like cpad_dirs/1.
sheet_label(none, _Keys) ->
    "missing";
sheet_label(_Sheet, Keys) ->
    case sprite_index(Keys) of
        ?SPRITE_RING -> "ring";
        ?SPRITE_DIAMOND -> "diamond (hold A)"
    end.

%% The touch readout, in the bottom screen's own coordinates -- what ctr:touch/0
%% returned, not where the square ended up. Returns iodata, like cpad_dirs/1.
touch_label(none) ->
    "-";
touch_label({Tx, Ty}) ->
    io_lib:format("~p, ~p", [Tx, Ty]).

%% The digital Circle Pad directions libctru derives from the stick. Printing
%% them shows the widened key bitmask arriving intact, next to the analog pair.
cpad_dirs(Keys) ->
    Names = [
        {?KEY_CPAD_UP, "up "},
        {?KEY_CPAD_DOWN, "down "},
        {?KEY_CPAD_LEFT, "left "},
        {?KEY_CPAD_RIGHT, "right "}
    ],
    case [Name || {Mask, Name} <- Names, (Keys band Mask) =/= 0] of
        [] -> "-";
        Dirs -> Dirs
    end.

%% Touch beats everything: it names a place rather than a direction, so there is
%% nothing sensible to blend it with. Otherwise the Circle Pad wins whenever it
%% is out of its deadzone, and failing that the D-pad.
move(_X, _Y, _Keys, _Pad, {Tx, Ty}) ->
    touch_pos({Tx, Ty});
move(X, Y, Keys, {Cx, Cy}, none) ->
    %% The pad's Y axis is positive upwards, the screen's is positive downwards.
    {Dx, Dy} =
        case {axis(Cx), axis(-Cy)} of
            {0, 0} ->
                {?SPEED * (dir(Keys, ?KEY_DRIGHT) - dir(Keys, ?KEY_DLEFT)),
                    ?SPEED * (dir(Keys, ?KEY_DDOWN) - dir(Keys, ?KEY_DUP))};
            Analog ->
                Analog
        end,
    X2 = clamp(X + Dx, 0, ?TOP_W - ?SIZE),
    Y2 = clamp(Y + Dy, 0, ?TOP_H - ?SIZE),
    {X2, Y2}.

%% A point on the 320x240 bottom screen -> the top-left corner of the square on
%% the 400x240 top screen. The widths differ, so X is scaled and Y is not; the
%% square is then centred on the finger, and clamped so a touch at the very edge
%% still leaves it fully on screen.
touch_pos({Tx, Ty}) ->
    X = clamp((Tx * ?TOP_W) div ?BOT_W - ?SIZE div 2, 0, ?TOP_W - ?SIZE),
    Y = clamp(Ty - ?SIZE div 2, 0, ?TOP_H - ?SIZE),
    {X, Y}.

%% One Circle Pad axis -> pixels per frame, at least 1 once past the deadzone so
%% a small deflection still moves.
axis(V) when V > ?CPAD_DEADZONE ->
    clamp(((V - ?CPAD_DEADZONE) * ?CPAD_SPEED) div (?CPAD_MAX - ?CPAD_DEADZONE),
        1, ?CPAD_SPEED);
axis(V) when V < -?CPAD_DEADZONE ->
    -axis(-V);
axis(_V) ->
    0.

dir(Keys, Mask) ->
    case (Keys band Mask) =/= 0 of
        true -> 1;
        false -> 0
    end.

clamp(V, Lo, _Hi) when V < Lo -> Lo;
clamp(V, _Lo, Hi) when V > Hi -> Hi;
clamp(V, _Lo, _Hi) -> V.

logger_loop() ->
    receive
        {pos, X, Y} ->
            io:format("square at (~p, ~p)~n", [X, Y]),
            logger_loop();
        stop ->
            io:format("bye~n"),
            ok
    end.
