%% Runs the demo's Erlang under a real AtomVM 0.6.6, on the host.
%%
%% This is not the 3DS: it is AtomVM's generic_unix platform, so there are no
%% :ctr NIFs and the terms are 64-bit rather than 32-bit. What it does prove is
%% that the language and standard-library features the demo now depends on
%% actually exist in AtomVM 0.6.6 and behave as expected — `band` against a
%% bitmask too large for an immediate integer, io_lib:format/2, list
%% comprehensions, float literals — none of which the cross-compiler can check.
%%
%% Run with tools/test_avm.sh.
%%
%% Copyright 2026 Karl Eklund
%%
%% SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
-module(avm_smoke).
-export([start/0]).

-define(KEY_A, 1).
-define(KEY_DUP, 64).
-define(KEY_CPAD_RIGHT, 16#10000000).
-define(KEY_CPAD_DOWN, 16#80000000).

start() ->
    Checks = keys_checks() ++ format_checks() ++ demo_checks() ++ touch_checks() ++
        sprite_checks(),
    Failures = [F || {fail, _, _, _} = F <- Checks],
    lists:foreach(
        fun({fail, What, Got, Want}) ->
            io:format("FAIL ~s: got ~p, want ~p~n", [What, Got, Want])
        end,
        Failures
    ),
    case Failures of
        [] ->
            io:format("AVM-OK: ~p checks passed~n", [length(Checks)]),
            ok;
        _ ->
            io:format("AVM-FAILED: ~p of ~p checks~n", [length(Failures), length(Checks)]),
            error
    end.

expect(What, Got, Want) ->
    case Got =:= Want of
        true -> {ok, What};
        false -> {fail, What, Got, Want}
    end.

%% The whole point of widening keys_held/0: masks above 2^27 have to survive
%% band, comparison and printing. On the 3DS the VM boxes these; here it does
%% not, but the BIF path taken is the same one.
keys_checks() ->
    Held = ?KEY_CPAD_DOWN bor ?KEY_CPAD_RIGHT bor ?KEY_A,
    [
        expect("cpad down bit survives band", Held band ?KEY_CPAD_DOWN, ?KEY_CPAD_DOWN),
        expect("cpad right bit survives band", Held band ?KEY_CPAD_RIGHT, ?KEY_CPAD_RIGHT),
        expect("button bit survives band", Held band ?KEY_A, ?KEY_A),
        expect("unset button reads zero", Held band ?KEY_DUP, 0),
        expect("bit 31 is positive", ?KEY_CPAD_DOWN > 0, true),
        expect("bit 31 value", ?KEY_CPAD_DOWN, 2147483648),
        expect("every key at once", 16#FFFFFFFF band ?KEY_CPAD_DOWN, ?KEY_CPAD_DOWN),
        expect("bor of all key bits", 16#FFFFFFFF, 4294967295)
    ].

%% draw_text/5 takes iodata, and the demo builds it with io_lib:format.
format_checks() ->
    [
        expect("format integers", lists:flatten(io_lib:format("~p, ~p", [12, -34])), "12, -34"),
        expect("format a large key mask",
            lists:flatten(io_lib:format("~p", [?KEY_CPAD_DOWN])), "2147483648"),
        expect("format a string", lists:flatten(io_lib:format("~s", ["hud"])), "hud")
    ].

%% The demo's own maths, executed by AtomVM rather than by OTP.
demo_checks() ->
    [
        expect("axis at full deflection", demo:axis(156), 4),
        expect("axis inside deadzone", demo:axis(10), 0),
        expect("axis negative", demo:axis(-156), -4),
        expect("pad up moves up the screen", demo:move(100, 100, 0, {0, 156}, none), {100, 96}),
        expect("pad right moves right", demo:move(100, 100, 0, {156, 0}, none), {104, 100}),
        expect("d-pad still works", demo:move(100, 100, ?KEY_DUP, {0, 0}, none), {100, 97}),
        %% List comprehension over the widened mask, as render/4 does each frame.
        expect("cpad_dirs on a big mask",
            lists:flatten(demo:cpad_dirs(?KEY_CPAD_DOWN bor ?KEY_CPAD_RIGHT)), "down right "),
        expect("cpad_dirs at rest", lists:flatten(demo:cpad_dirs(0)), "-"),
        %% Float literals reach the VM: draw_text/5 is called with 0.5 and 0.4.
        expect("float literal is a float", is_float(0.5), true),
        expect("float arithmetic", 0.5 * 2, 1.0)
    ].

%% ctr:touch/0 returns `{X, Y} | none`, so the demo's hot loop dispatches every
%% frame on a two-clause head that mixes a tuple pattern with an atom. AtomVM has
%% to select the right clause, and touch_pos/1 has to do its scaling with the
%% VM's own div and multiplication -- neither is exercised by the host OTP run.
touch_checks() ->
    [
        expect("touch maps the screen centre", demo:touch_pos({160, 120}), {188, 108}),
        expect("touch x is stretched by 400/320", demo:touch_pos({256, 120}), {308, 108}),
        expect("touch clamps at the far corner", demo:touch_pos({319, 239}), {376, 216}),
        %% Clause selection: the atom none must not match the tuple head.
        expect("no touch falls through to the stick",
            demo:move(100, 100, 0, {156, 0}, none), {104, 100}),
        expect("a touch overrides the stick",
            demo:move(100, 100, 0, {-156, 0}, {160, 120}), {188, 108}),
        %% A touch at the origin is a touch, not an absence of one.
        expect("touch at (0, 0) moves the square", demo:move(100, 100, 0, {0, 0}, {0, 0}), {0, 0}),
        %% The HUD line, built the way render/5 builds it.
        expect("touch label", lists:flatten(demo:touch_label({12, 34})), "12, 34"),
        expect("touch label at rest", lists:flatten(demo:touch_label(none)), "-")
    ].

%% The sprite maths and the sheet-handle dispatch, run by AtomVM.
%%
%% There are no :ctr NIFs here, so nothing is loaded and nothing is drawn. What
%% this does exercise is the shape the demo asks the VM for every frame once a
%% sheet is in play: a clause head that selects on `none' versus an integer
%% handle -- the same two-clause pattern ctr:touch/0 needs, but with an integer
%% rather than a tuple on the other side -- and a div by 2 of a *negative*
%% number, which is how the 32px sprite is centred on the 24px square. AtomVM's
%% div truncates toward zero like OTP's; if it did not, the sprite would sit a
%% pixel off and only a 3DS would say so.
sprite_checks() ->
    Sheet = 16,
    [
        expect("sprite centred on the square", demo:sprite_pos({100, 100}), {96, 96}),
        expect("negative offset does not go off the left edge", demo:sprite_pos({0, 0}), {0, 0}),
        expect("sprite clamped at the far corner", demo:sprite_pos({376, 216}), {368, 208}),
        %% div/2 of a negative number, isolated from the clamps around it.
        expect("div of a negative rounds toward zero", (24 - 32) div 2, -4),
        expect("no keys picks the first sprite", demo:sprite_index(0), 0),
        expect("A picks the second sprite", demo:sprite_index(1), 1),
        %% band against a mask well past 2^27 must not be read as the A bit.
        expect("cpad down is not A", demo:sprite_index(?KEY_CPAD_DOWN), 0),
        %% Clause selection on an atom versus an integer, which is how the demo
        %% decides between a sprite and the fallback square each frame.
        expect("no sheet label", lists:flatten(demo:sheet_label(none, 0)), "missing"),
        expect("sheet label", lists:flatten(demo:sheet_label(Sheet, 0)), "diamond (hold A)"),
        expect("sheet label with A", lists:flatten(demo:sheet_label(Sheet, 1)), "ring"),
        %% A handle is an integer the app carries around and hands back; make
        %% sure the VM treats it as one rather than as something opaque.
        expect("a handle is an integer", is_integer(Sheet), true),
        expect("a handle survives being carried", element(1, {Sheet, ignored}), 16)
    ].
