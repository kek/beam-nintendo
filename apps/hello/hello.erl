%% M1 smoke test: a real BEAM module running on the 3DS.
%% start/0 is the entry point invoked by the ctr platform's main.c.
-module(hello).
-export([start/0]).

start() ->
    erlang:display(<<"Hello from BEAM on the Nintendo 3DS!">>),
    erlang:display(<<"AtomVM is interpreting real Erlang bytecode.">>),
    ok.
