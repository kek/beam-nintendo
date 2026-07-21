%% M2 interactive demo: real Erlang concurrency driven by 3DS buttons.
%%
%% A separate `counter' process owns the state; the main process polls input
%% each frame and sends it messages. Exercises spawn/send/receive plus the
%% :ctr input NIFs. Uses the bundled AtomVM standard library (spawn/1, io).
%%
%%   A     -> increment
%%   B     -> decrement
%%   START -> quit
-module(demo).
-export([start/0]).

%% libctru HID bitmasks (see 3ds/services/hid.h).
-define(KEY_A, 1).
-define(KEY_B, 2).
-define(KEY_START, 8).

start() ->
    io:format("AtomVM interactive demo on the 3DS~n"),
    io:format("A = +1   B = -1   START = quit~n"),
    Counter = spawn(fun() -> counter_loop(0) end),
    main_loop(Counter),
    ok.

main_loop(Counter) ->
    case ctr:main_loop() of
        false ->
            Counter ! stop;
        true ->
            ctr:scan_input(),
            Keys = ctr:keys_down(),
            case (Keys band ?KEY_START) =/= 0 of
                true ->
                    Counter ! stop;
                false ->
                    maybe_send(Counter, Keys band ?KEY_A, incr),
                    maybe_send(Counter, Keys band ?KEY_B, decr),
                    ctr:wait_vblank(),
                    main_loop(Counter)
            end
    end.

maybe_send(_Counter, 0, _Msg) ->
    ok;
maybe_send(Counter, _Pressed, Msg) ->
    Counter ! Msg,
    ok.

counter_loop(N) ->
    receive
        incr ->
            N2 = N + 1,
            io:format("count = ~p~n", [N2]),
            counter_loop(N2);
        decr ->
            N2 = N - 1,
            io:format("count = ~p~n", [N2]),
            counter_loop(N2);
        stop ->
            io:format("counter stopped~n"),
            ok
    end.
