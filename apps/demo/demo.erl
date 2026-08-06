%% Graphics + input demo: move a square around the top screen and label it with
%% text drawn on that same screen.
%%
%% The square follows the Circle Pad's true analog deflection (ctr:circle_pad/0)
%% or the D-pad, and its coordinates are drawn on the top screen with citro2d
%% text (ctr:draw_text/5) rather than printed to the bottom-screen console --
%% which is the point of the text NIFs. A separate logger process still mirrors
%% them to the console, so the console keeps working alongside citro2d text, and
%% graphics + text + input + concurrency are all exercised at once.
%%
%%   Circle Pad -> move the square (speed follows deflection)
%%   D-pad      -> move the square (fixed speed)
%%   START      -> quit
-module(demo).
-export([start/0]).

%% The movement maths is pure, so it is unit-tested on the host, where a stick
%% deflection can be made up. Compile with -DTEST; see test/host/demo_tests.erl.
-ifdef(TEST).
-export([move/4, axis/1, cpad_dirs/1]).
-endif.

%% libctru HID bitmasks (3ds/services/hid.h). The KEY_CPAD_* bits sit at 28-31
%% and only reach Erlang because keys_held/0 stopped masking to 0xFFFF.
-define(KEY_START, 8).
-define(KEY_DRIGHT, 16).
-define(KEY_DLEFT, 32).
-define(KEY_DUP, 64).
-define(KEY_DDOWN, 128).
-define(KEY_CPAD_RIGHT, 16#10000000).
-define(KEY_CPAD_LEFT, 16#20000000).
-define(KEY_CPAD_UP, 16#40000000).
-define(KEY_CPAD_DOWN, 16#80000000).

%% Top screen is 400x240.
-define(TOP_W, 400).
-define(TOP_H, 240).
-define(SIZE, 24).
-define(SPEED, 3).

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
    io:format("Circle Pad or D-pad moves the square. START = quit~n"),
    Logger = spawn(fun logger_loop/0),
    X0 = (?TOP_W - ?SIZE) div 2,
    Y0 = (?TOP_H - ?SIZE) div 2,
    loop(X0, Y0, Logger).

loop(X, Y, Logger) ->
    case ctr:main_loop() of
        false ->
            Logger ! stop;
        true ->
            ctr:scan_input(),
            Held = ctr:keys_held(),
            Down = ctr:keys_down(),
            case (Down band ?KEY_START) =/= 0 of
                true ->
                    Logger ! stop;
                false ->
                    %% Analog values reflect the same scan_input as the bitmasks.
                    Pad = ctr:circle_pad(),
                    {X2, Y2} = move(X, Y, Held, Pad),
                    render(X2, Y2, Held, Pad),
                    case {X2, Y2} =/= {X, Y} of
                        true -> Logger ! {pos, X2, Y2};
                        false -> ok
                    end,
                    loop(X2, Y2, Logger)
            end
    end.

render(X, Y, Held, {Cx, Cy}) ->
    ctr:frame_begin(?BG),
    ctr:draw_rect(X, Y, ?SIZE, ?SIZE, ?FG),
    ctr:draw_text(8, 8, ?TEXT_SCALE, ?INK, io_lib:format("square ~p, ~p", [X, Y])),
    ctr:draw_text(8, 8 + ?LINE_H, ?TEXT_SCALE, ?INK,
        io_lib:format("cpad ~p, ~p", [Cx, Cy])),
    ctr:draw_text(8, 8 + 2 * ?LINE_H, ?TEXT_SCALE, ?INK_DIM,
        ["held ", cpad_dirs(Held)]),
    ctr:draw_text(8, ?TOP_H - 20, ?HINT_SCALE, ?INK_DIM,
        "Circle Pad or D-pad to move, START to quit"),
    ctr:frame_end().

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

%% The Circle Pad wins whenever it is out of its deadzone; otherwise the D-pad.
move(X, Y, Keys, {Cx, Cy}) ->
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
