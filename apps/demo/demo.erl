%% M3 graphics demo: move a square around the top screen with the D-pad.
%%
%% Draws with citro2d via the :ctr graphics NIFs, reads the D-pad each frame,
%% and hands position updates to a separate logger process (spawn/send/receive)
%% that prints to the bottom-screen console. So: graphics + input + concurrency
%% together, all driven from Erlang.
%%
%%   D-pad -> move the square
%%   START -> quit
-module(demo).
-export([start/0]).

%% libctru HID bitmasks (3ds/services/hid.h).
-define(KEY_START, 8).
-define(KEY_DRIGHT, 16).
-define(KEY_DLEFT, 32).
-define(KEY_DUP, 64).
-define(KEY_DDOWN, 128).

%% Top screen is 400x240.
-define(TOP_W, 400).
-define(TOP_H, 240).
-define(SIZE, 24).
-define(SPEED, 3).
-define(BG, 16#101828).
-define(FG, 16#68B0D8).

start() ->
    io:format("Move the square with the D-pad. START = quit~n"),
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
                    {X2, Y2} = move(X, Y, Held),
                    render(X2, Y2),
                    case {X2, Y2} =/= {X, Y} of
                        true -> Logger ! {pos, X2, Y2};
                        false -> ok
                    end,
                    loop(X2, Y2, Logger)
            end
    end.

render(X, Y) ->
    ctr:frame_begin(?BG),
    ctr:draw_rect(X, Y, ?SIZE, ?SIZE, ?FG),
    ctr:frame_end().

move(X, Y, Keys) ->
    Dx = dir(Keys, ?KEY_DRIGHT) - dir(Keys, ?KEY_DLEFT),
    Dy = dir(Keys, ?KEY_DDOWN) - dir(Keys, ?KEY_DUP),
    X2 = clamp(X + Dx * ?SPEED, 0, ?TOP_W - ?SIZE),
    Y2 = clamp(Y + Dy * ?SPEED, 0, ?TOP_H - ?SIZE),
    {X2, Y2}.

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
