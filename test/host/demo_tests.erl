%% Host unit tests for the demo's pure movement maths.
%%
%% The demo runs on a 3DS, but move/5, axis/1, cpad_dirs/1, touch_pos/1,
%% touch_label/1, sprite_pos/1 and sprite_index/1 touch no NIFs, so a made-up
%% stick deflection or finger can be checked here. That matters most where two
%% coordinate spaces disagree: the Circle Pad reads positive upwards while the
%% screen counts downwards, a touch arrives in the bottom screen's 320-wide
%% space while the square lives on the 400-wide top screen, and the sprite is
%% wider than the square whose position it follows. None of those would be
%% caught by anything short of hardware.
%%
%% Run with tools/test_host.sh (which compiles demo.erl with -DTEST).
%%
%% Copyright 2026 Karl Eklund
%%
%% SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
-module(demo_tests).
-export([run/0]).

-define(KEY_A, 1).
-define(KEY_TOUCH, 16#00100000).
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
-define(NO_TOUCH, none).

%% The sprite is 32 across against the square's 24, so it sits 4px up and left of
%% the tracked position and its own travel stops 8px earlier on each axis.
-define(SPRITE_MAX_X, 368).
-define(SPRITE_MAX_Y, 208).

%% Any live handle will do: sprite_pos/1 and sheet_label/2 only distinguish
%% `none' from "something". The value is one the platform layer could really
%% mint -- generation 1, slot 0 -- rather than a bare 1, so the test does not
%% quietly encode an assumption that handles are small.
-define(SHEET, 16).

run() ->
    Results =
        axis_tests() ++ analog_move_tests() ++ dpad_move_tests() ++
            clamp_tests() ++ cpad_dirs_tests() ++ touch_pos_tests() ++
            touch_move_tests() ++ touch_label_tests() ++
            sprite_pos_tests() ++ sprite_index_tests() ++ sheet_label_tests(),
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
        expect("pad right moves right", demo:move(100, 100, 0, {156, 0}, ?NO_TOUCH), {104, 100}),
        expect("pad left moves left", demo:move(100, 100, 0, {-156, 0}, ?NO_TOUCH), {96, 100}),
        %% The inversion: pad Y is positive up, screen Y is positive down.
        expect("pad up moves up the screen", demo:move(100, 100, 0, {0, 156}, ?NO_TOUCH),
            {100, 96}),
        expect("pad down moves down the screen", demo:move(100, 100, 0, {0, -156}, ?NO_TOUCH),
            {100, 104}),
        expect("pad diagonal moves both axes", demo:move(100, 100, 0, {156, 156}, ?NO_TOUCH),
            {104, 96}),
        expect("pad at rest does not drift", demo:move(100, 100, 0, ?NO_PAD, ?NO_TOUCH),
            {100, 100}),
        expect("pad inside deadzone does not drift", demo:move(100, 100, 0, {12, -9}, ?NO_TOUCH),
            {100, 100})
    ].

dpad_move_tests() ->
    [
        %% Existing D-pad behaviour, unchanged: fixed 3px per frame.
        expect("d-pad right", demo:move(100, 100, ?KEY_DRIGHT, ?NO_PAD, ?NO_TOUCH), {103, 100}),
        expect("d-pad left", demo:move(100, 100, ?KEY_DLEFT, ?NO_PAD, ?NO_TOUCH), {97, 100}),
        expect("d-pad up", demo:move(100, 100, ?KEY_DUP, ?NO_PAD, ?NO_TOUCH), {100, 97}),
        expect("d-pad down", demo:move(100, 100, ?KEY_DDOWN, ?NO_PAD, ?NO_TOUCH), {100, 103}),
        expect("opposed d-pad cancels",
            demo:move(100, 100, ?KEY_DLEFT bor ?KEY_DRIGHT, ?NO_PAD, ?NO_TOUCH), {100, 100}),
        %% A resting stick must not swallow the D-pad, and a deflected one wins.
        expect("d-pad works with the stick at rest",
            demo:move(100, 100, ?KEY_DRIGHT, {3, -2}, ?NO_TOUCH), {103, 100}),
        expect("stick overrides an opposing d-pad",
            demo:move(100, 100, ?KEY_DLEFT, {156, 0}, ?NO_TOUCH), {104, 100}),
        %% The widened bitmask also carries KEY_CPAD_*; those bits must not be
        %% mistaken for D-pad bits.
        expect("cpad bits alone do not move the square",
            demo:move(100, 100, ?KEY_CPAD_RIGHT bor ?KEY_CPAD_DOWN, ?NO_PAD, ?NO_TOUCH),
            {100, 100}),
        %% KEY_TOUCH rides in the same bitmask. ctr:touch/0 already reports the
        %% contact, so the bit itself must be inert here -- reading it as a
        %% direction would drift the square whenever the screen is touched.
        expect("the KEY_TOUCH bit alone does not move the square",
            demo:move(100, 100, ?KEY_TOUCH, ?NO_PAD, ?NO_TOUCH), {100, 100})
    ].

clamp_tests() ->
    [
        expect("clamped at the left edge", demo:move(0, 0, ?KEY_DLEFT, ?NO_PAD, ?NO_TOUCH),
            {0, 0}),
        expect("clamped at the top edge", demo:move(0, 0, ?KEY_DUP, ?NO_PAD, ?NO_TOUCH), {0, 0}),
        expect("clamped at the bottom right",
            demo:move(?MAX_X, ?MAX_Y, 0, {156, -156}, ?NO_TOUCH), {?MAX_X, ?MAX_Y}),
        expect("stops exactly on the right edge",
            demo:move(?MAX_X - 2, 100, 0, {156, 0}, ?NO_TOUCH), {?MAX_X, 100})
    ].

%% A touch is a point on the 320x240 bottom screen; the square's corner is a
%% point on the 400x240 top screen. Three things happen between them: the width
%% is scaled by 400/320, the square is centred on the finger, and the result is
%% clamped on screen. The height is *not* scaled -- both screens are 240 tall,
%% and scaling it would be an easy and invisible mistake.
touch_pos_tests() ->
    [
        expect("centre of the touch screen maps to centre of the top screen",
            demo:touch_pos({160, 120}), {188, 108}),
        %% 160/320 of the width -> 200/400 of the width, less half the square.
        expect("touch x is stretched by 400/320", demo:touch_pos({256, 120}), {308, 108}),
        expect("touch y is not scaled", demo:touch_pos({160, 60}), {188, 48}),
        expect("touch y is not scaled, low", demo:touch_pos({160, 180}), {188, 168}),
        %% Centring: the corner sits half a square up and left of the finger.
        expect("the square is centred on the finger", demo:touch_pos({80, 100}), {88, 88}),
        %% Edges clamp instead of hanging the square off the screen.
        expect("touch at the top-left corner clamps", demo:touch_pos({0, 0}), {0, 0}),
        expect("touch at the bottom-right corner clamps",
            demo:touch_pos({319, 239}), {?MAX_X, ?MAX_Y}),
        expect("touch on the right edge clamps in x", demo:touch_pos({319, 120}),
            {?MAX_X, 108}),
        expect("touch on the bottom edge clamps in y", demo:touch_pos({160, 239}),
            {188, ?MAX_Y})
    ].

touch_move_tests() ->
    [
        %% Absolute: where the square was, and what the stick and D-pad say, are
        %% all irrelevant while a finger is down.
        expect("touch jumps the square from anywhere",
            demo:move(0, 0, 0, ?NO_PAD, {160, 120}), {188, 108}),
        expect("touch from the far corner lands in the same place",
            demo:move(?MAX_X, ?MAX_Y, 0, ?NO_PAD, {160, 120}), {188, 108}),
        expect("touch beats a fully deflected stick",
            demo:move(100, 100, 0, {-156, 156}, {160, 120}), {188, 108}),
        expect("touch beats the d-pad",
            demo:move(100, 100, ?KEY_DLEFT, ?NO_PAD, {160, 120}), {188, 108}),
        %% The trap ctr_touch_position/5 exists to avoid, seen from Erlang: a
        %% touch at the origin is a real touch, not an absent one.
        expect("a touch at (0, 0) still moves the square",
            demo:move(100, 100, 0, ?NO_PAD, {0, 0}), {0, 0}),
        %% And with no finger down the other inputs work exactly as before.
        expect("no touch falls through to the stick",
            demo:move(100, 100, 0, {156, 0}, ?NO_TOUCH), {104, 100}),
        expect("no touch falls through to the d-pad",
            demo:move(100, 100, ?KEY_DUP, ?NO_PAD, ?NO_TOUCH), {100, 97})
    ].

%% The HUD line, in the bottom screen's coordinates rather than the square's.
touch_label_tests() ->
    [
        expect("no touch", flat(demo:touch_label(none)), "-"),
        expect("touch at the centre", flat(demo:touch_label({160, 120})), "160, 120"),
        expect("touch at the origin", flat(demo:touch_label({0, 0})), "0, 0"),
        expect("touch at the far corner", flat(demo:touch_label({319, 239})), "319, 239")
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

%% Where the 32px sprite goes for a given 24px square position. The two sizes
%% differ, so an implementation that just drew the sprite at {X, Y} would look
%% almost right on hardware and be 4px out -- and would hang off the right and
%% bottom edges at the extremes, which is the part these pin.
sprite_pos_tests() ->
    [
        expect("sprite centred on the square", demo:sprite_pos({100, 100}), {96, 96}),
        expect("sprite at the origin does not go negative", demo:sprite_pos({0, 0}), {0, 0}),
        %% The offset is -4, so x=4 is the first position that is not clamped.
        expect("sprite just inside the left edge", demo:sprite_pos({4, 4}), {0, 0}),
        expect("sprite one pixel further in", demo:sprite_pos({5, 5}), {1, 1}),
        %% The square's own limit is 376,216; the sprite's is 8px less on each
        %% axis, so at the square's far corner the sprite has to be held back.
        expect("sprite clamped at the far corner",
            demo:sprite_pos({?MAX_X, ?MAX_Y}), {?SPRITE_MAX_X, ?SPRITE_MAX_Y}),
        expect("sprite clamped on x alone",
            demo:sprite_pos({?MAX_X, 100}), {?SPRITE_MAX_X, 96}),
        expect("sprite clamped on y alone",
            demo:sprite_pos({100, ?MAX_Y}), {96, ?SPRITE_MAX_Y}),
        %% The last position where neither axis is clamped.
        expect("sprite just inside the far corner",
            demo:sprite_pos({372, 212}), {368, 208}),
        %% Axes must not be swapped: 208 is a legal y and 368 is not.
        expect("sprite axes are not swapped", demo:sprite_pos({208, 208}), {204, 204})
    ].

%% Which sprite of the sheet the A button selects. Index 0 and index 1 are two
%% different images in assets/sprites.t3s, and the platform layer bounds-checks
%% the value, so a wrong one is a badarg rather than a wrong picture.
sprite_index_tests() ->
    [
        expect("no keys picks the first sprite", demo:sprite_index(0), 0),
        expect("A picks the second sprite", demo:sprite_index(?KEY_A), 1),
        expect("A plus another key still picks the second",
            demo:sprite_index(?KEY_A bor ?KEY_DUP), 1),
        %% A d-pad direction must not be read as the A button.
        expect("d-pad up is not A", demo:sprite_index(?KEY_DUP), 0),
        %% Nor must a Circle Pad bit, which is where masking mistakes show up.
        expect("cpad down is not A", demo:sprite_index(?KEY_CPAD_DOWN), 0),
        expect("every key at once includes A", demo:sprite_index(16#FFFFFFFF), 1)
    ].

%% The HUD's sheet line, which is the only readout saying whether the texture
%% loaded at all -- on hardware it is how a missing asset is told from a black
%% sprite.
sheet_label_tests() ->
    [
        expect("no sheet", flat(demo:sheet_label(none, 0)), "missing"),
        expect("no sheet, A held", flat(demo:sheet_label(none, ?KEY_A)), "missing"),
        expect("sheet loaded, first sprite",
            flat(demo:sheet_label(?SHEET, 0)), "diamond (hold A)"),
        expect("sheet loaded, A held", flat(demo:sheet_label(?SHEET, ?KEY_A)), "ring")
    ].

flat(IoData) ->
    lists:flatten(IoData).
