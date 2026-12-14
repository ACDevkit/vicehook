"""Associate ViceHook's layered window with its fullscreen XWayland owner."""
import argparse
import os
import time
from Xlib import X, display, error
from Xlib.protocol.event import ClientMessage

def choose(rows):
    games = [r for r in rows if r[3] and not r[4] and not r[5]]
    if len(games) != 1:
        return
    game, pid, size, *_ = games[0]
    candidates = [w for w,p,s,full,hook,alpha in rows
                  if p == pid and w != game and s == size and (hook or alpha)]
    if len(candidates) == 1:
        return game, candidates[0]

def main(parent):
    d = display.Display()
    root = d.screen().root
    clients, state, fullscreen, pid = map(d.intern_atom, (
        '_NET_CLIENT_LIST_STACKING', '_NET_WM_STATE', '_NET_WM_STATE_FULLSCREEN', '_NET_WM_PID'))
    def values(w, atom):
        prop = w.get_full_property(atom, X.AnyPropertyType)
        return list(prop.value) if prop else []
    restack = d.intern_atom("_NET_RESTACK_WINDOW")
    while parent is None or os.path.exists(f"/proc/{parent}"):
        rows = []
        for xid in values(root, clients):
            w = d.create_resource_object('window', int(xid))
            try:
                cls = ' '.join(w.get_wm_class() or ()).lower()
                if 'vodka.exe' not in cls and 'vicehookoverlay' not in cls:
                    continue
                ids = values(w, pid)
                if not ids or w.get_attributes().map_state != X.IsViewable:
                    continue
                g = w.get_geometry()
                rows.append((w, ids[0], (g.width,g.height), fullscreen in values(w,state),
                             'vicehookoverlay' in cls, g.depth == 32))
            except error.XError:
                continue
        pair = choose(rows)
        if pair:
            game, overlay = pair
            try:
                owner = overlay.get_wm_transient_for()
                if not owner or owner == root:
                    overlay.set_wm_transient_for(game)
                    d.sync()
                    print('Owner verified:', overlay.get_wm_transient_for() == game, overlay, game, flush=True)
                stack = [r[0] for r in rows]
                if stack.index(overlay) < stack.index(game) and overlay.get_wm_transient_for() == game:
                    # Raise only relative to the game, without taking keyboard focus.
                    request = ClientMessage(window=overlay, client_type=restack,
                                            data=(32, [1, game.id, X.Above, 0, 0]))
                    root.send_event(request, event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
                    d.flush()
            except error.XError:
                pass
        time.sleep(0.5 if rows else 2)
if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--parent", type=int, help="Stop when this launcher PID exits")
    main(parser.parse_args().parent)
