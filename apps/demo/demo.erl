%% M2 interactive demo: real Erlang concurrency driven by 3DS buttons.
%%
%% A separate `counter' process owns the state; the main process polls input
%% each frame and sends it messages. Exercises spawn/send/receive plus the
%% :ctr input NIFs.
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
    erlang:display(<<"AtomVM interactive demo on the 3DS">>),
    erlang:display(<<"A = +1   B = -1   START = quit">>),
    %% spawn_opt/2 is a registered AtomVM NIF; plain spawn/1 lives in the
    %% (unbundled) estdlib erlang.beam, so call the NIF directly.
    Counter = spawn_opt(fun() -> counter_loop(0) end, []),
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
            erlang:display(N2),
            counter_loop(N2);
        decr ->
            N2 = N - 1,
            erlang:display(N2),
            counter_loop(N2);
        stop ->
            erlang:display(<<"counter stopped">>),
            ok
    end.
