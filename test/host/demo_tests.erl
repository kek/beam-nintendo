%% Host unit tests for the demo's pure movement maths.
%%
%% The demo runs on a 3DS, but move/4, axis/1 and cpad_dirs/1 touch no NIFs, so
%% a made-up stick deflection can be checked here. That matters most for the Y
%% axis: the Circle Pad reads positive upwards while the screen counts downwards,
%% an inversion nothing but hardware would otherwise catch.
%%
%% Run with tools/test_host.sh (which compiles demo.erl with -DTEST).
%%
%% Copyright 2026 Karl Eklund
%%
%% SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
-module(demo_tests).
-export([run/0]).

-define(KEY_DRIGHT, 16).
-define(KEY_DLEFT, 32).
-define(KEY_DUP, 64).
-define(KEY_DDOWN, 128).
-define(KEY_CPAD_RIGHT, 16#10000000).
-define(KEY_CPAD_LEFT, 16#20000000).
-define(KEY_CPAD_UP, 16#40000000).
-define(KEY_CPAD_DOWN, 16#80000000).

%% Mirrors of the demo's own geometry, spelled out so a changed constant shows up
%% as a failing expectation rather than a silently rewritten test.
-define(MAX_X, 376).
-define(MAX_Y, 216).
-define(NO_PAD, {0, 0}).

run() ->
    Results =
        axis_tests() ++ analog_move_tests() ++ dpad_move_tests() ++
            clamp_tests() ++ cpad_dirs_tests(),
    Failures = [F || {fail, _, _, _} = F <- Results],
    lists:foreach(
        fun({fail, What, Got, Want}) ->
            io:format("FAIL ~s: got ~p, want ~p~n", [What, Got, Want])
        end,
        Failures
    ),
    case Failures of
        [] ->
            io:format("ok: ~p checks passed~n", [length(Results)]),
            halt(0);
        _ ->
            io:format("FAILED: ~p of ~p checks~n", [length(Failures), length(Results)]),
            halt(1)
    end.

expect(What, Got, Want) ->
    case Got =:= Want of
        true -> {ok, What};
        false -> {fail, What, Got, Want}
    end.

axis_tests() ->
    [
        expect("axis at rest", demo:axis(0), 0),
        expect("axis inside deadzone", demo:axis(20), 0),
        expect("axis inside deadzone, negative", demo:axis(-20), 0),
        %% Just past the deadzone must still move, or the stick feels dead.
        expect("axis just past deadzone", demo:axis(21), 1),
        expect("axis just past deadzone, negative", demo:axis(-21), -1),
        expect("axis half deflection", demo:axis(88), 2),
        expect("axis full deflection", demo:axis(156), 4),
        expect("axis full deflection, negative", demo:axis(-156), -4),
        %% Some units read past the nominal 156; speed must not run away.
        expect("axis over-deflection is capped", demo:axis(200), 4),
        expect("axis over-deflection is capped, negative", demo:axis(-200), -4)
    ].

analog_move_tests() ->
    [
        expect("pad right moves right", demo:move(100, 100, 0, {156, 0}), {104, 100}),
        expect("pad left moves left", demo:move(100, 100, 0, {-156, 0}), {96, 100}),
        %% The inversion: pad Y is positive up, screen Y is positive down.
        expect("pad up moves up the screen", demo:move(100, 100, 0, {0, 156}), {100, 96}),
        expect("pad down moves down the screen", demo:move(100, 100, 0, {0, -156}), {100, 104}),
        expect("pad diagonal moves both axes", demo:move(100, 100, 0, {156, 156}), {104, 96}),
        expect("pad at rest does not drift", demo:move(100, 100, 0, ?NO_PAD), {100, 100}),
        expect("pad inside deadzone does not drift", demo:move(100, 100, 0, {12, -9}), {100, 100})
    ].

dpad_move_tests() ->
    [
        %% Existing D-pad behaviour, unchanged: fixed 3px per frame.
        expect("d-pad right", demo:move(100, 100, ?KEY_DRIGHT, ?NO_PAD), {103, 100}),
        expect("d-pad left", demo:move(100, 100, ?KEY_DLEFT, ?NO_PAD), {97, 100}),
        expect("d-pad up", demo:move(100, 100, ?KEY_DUP, ?NO_PAD), {100, 97}),
        expect("d-pad down", demo:move(100, 100, ?KEY_DDOWN, ?NO_PAD), {100, 103}),
        expect("opposed d-pad cancels", demo:move(100, 100, ?KEY_DLEFT bor ?KEY_DRIGHT, ?NO_PAD),
            {100, 100}),
        %% A resting stick must not swallow the D-pad, and a deflected one wins.
        expect("d-pad works with the stick at rest",
            demo:move(100, 100, ?KEY_DRIGHT, {3, -2}), {103, 100}),
        expect("stick overrides an opposing d-pad",
            demo:move(100, 100, ?KEY_DLEFT, {156, 0}), {104, 100}),
        %% The widened bitmask also carries KEY_CPAD_*; those bits must not be
        %% mistaken for D-pad bits.
        expect("cpad bits alone do not move the square",
            demo:move(100, 100, ?KEY_CPAD_RIGHT bor ?KEY_CPAD_DOWN, ?NO_PAD), {100, 100})
    ].

clamp_tests() ->
    [
        expect("clamped at the left edge", demo:move(0, 0, ?KEY_DLEFT, ?NO_PAD), {0, 0}),
        expect("clamped at the top edge", demo:move(0, 0, ?KEY_DUP, ?NO_PAD), {0, 0}),
        expect("clamped at the bottom right",
            demo:move(?MAX_X, ?MAX_Y, 0, {156, -156}), {?MAX_X, ?MAX_Y}),
        expect("stops exactly on the right edge",
            demo:move(?MAX_X - 2, 100, 0, {156, 0}), {?MAX_X, 100})
    ].

cpad_dirs_tests() ->
    [
        expect("no cpad direction", flat(demo:cpad_dirs(0)), "-"),
        expect("cpad up", flat(demo:cpad_dirs(?KEY_CPAD_UP)), "up "),
        expect("cpad down", flat(demo:cpad_dirs(?KEY_CPAD_DOWN)), "down "),
        expect("cpad left", flat(demo:cpad_dirs(?KEY_CPAD_LEFT)), "left "),
        expect("cpad right", flat(demo:cpad_dirs(?KEY_CPAD_RIGHT)), "right "),
        expect("cpad diagonal", flat(demo:cpad_dirs(?KEY_CPAD_UP bor ?KEY_CPAD_LEFT)), "up left "),
        %% A plain button must not be read as a stick direction.
        expect("d-pad up is not a cpad direction", flat(demo:cpad_dirs(?KEY_DUP)), "-")
    ].

flat(IoData) ->
    lists:flatten(IoData).
