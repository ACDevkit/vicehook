#!/usr/bin/env python3
"""Makes the UI mod for the PhoneApp example from your own game files.

    python make_mod.py <ui> <mod>

<ui>  : where `vicerpf convert` wrote the three stock layouts (see ../README.md)
<mod> : the mod folder to write, for `vicerpf mod pack`

Nothing of the game's is shipped with this script: it reads the stock XML and writes it back with a few additions.
Every place it edits must be found (most exactly once, a few as the first at their depth), so on another game build
it stops with a message instead of writing a wrong file.
"""
import copy
import os
import sys
import xml.etree.ElementTree as ET

ARCHIVE = "data.rpf/7586dd004de05e68.rpf"       # the phone's UI
LAUNCHER = "9645f8a2a96c09f2.zmt.xml"           # the phone's flow: which app screens exist and how to reach them
HOME = "f1a2138fa194fa06.zmt.xml"               # phone/app_homescreen/screens/homescreen_main
SCREEN = "a7e0bb0b4392d007.zmt.xml"             # phone/app_sandbox/screens/app_sandbox_main: our screen
NAMED_ARCHIVE = "data.rpf/data/ui/ui_content.rpf"  # the same, as vicerpf 0.3.4 names them
NAMED_LAUNCHER = "phone/phone_launcher.zmt.xml"
NAMED_HOME = "phone/app_homescreen/screens/homescreen_main.zmt.xml"
NAMED_SCREEN = "phone/app_sandbox/screens/app_sandbox_main.zmt.xml"
FLOW = "phone/app_sandbox/flow/app_sandbox"     # the flow that shows SCREEN: a test app the game ships but never opens
FOCUS = "ScriptDatastoreRoot.examplephoneapp.focus"  # the bool the plugin publishes
NAME = "Example"                                # the name under the tile


def once(text, old):
    assert text.count(old) == 1, "expected exactly once in the stock file: " + old.strip()[:70]
    return text.index(old)


def launcher(src, dst):
    """A new app state `app_example` that hosts FLOW, and the link `to_app_example` from the home screen to it."""
    tree = ET.parse(src)
    root = tree.getroot()
    parent = {c: p for p in root.iter() for c in p}

    def one(what, test):
        found = [e for e in root.iter("Item") if test(e)]
        assert len(found) == 1, "expected exactly once in the launcher: " + what
        return found[0]

    res = one("the weather app's resource", lambda e: e.get("type") == "rage__fwuiFlowBlockStreamingDependencyResource"
              and e.findtext("Name") == "phone/app_weather/flow/app_weather")
    ours = copy.deepcopy(res)
    ours.find("Name").text = FLOW
    parent[res].append(ours)

    home = one("app_homescreen_view", lambda e: e.findtext("ID") == "app_homescreen_view")
    links = home.find("LinkMap")
    link = copy.deepcopy(next(e for e in links if e.get("key") == "to_app_weather"))
    link.set("key", "to_app_example")
    target = link.findall(".//pathElements/Item")[-1]
    assert target.text == "app_weather"
    target.text = "app_example"
    links.append(link)

    app = one("app_weather", lambda e: e.findtext("ID") == "app_weather")
    ours = copy.deepcopy(app)  # with its exit_app link back to the home screen
    ours.find("ID").text = "app_example"
    ours.find("State/Name").text = FLOW
    parent[app].append(ours)

    ET.indent(tree, "  ")
    tree.write(dst, encoding="UTF-8", xml_declaration=True)


def home_screen(src, dst):
    """A second Accept hotkey that follows the link while our tile has focus, and a name pill for it."""
    x = open(src, encoding="utf-8").read()
    i = x.index("      </Behaviors>")  # the screen's own behaviours: the first at this depth
    x = x[:i] + """        <Item type="uiScreenHotkeyBehavior">
          <Name>exampleOpen</Name>
          <FlowOp>
            <Link>to_app_example</Link>
          </FlowOp>
          <HintText>IB_SELECT</HintText>
          <HintVisible value="bool:false" />
          <Message>rage__fwuiInputMessageAccept</Message>
        </Item>
""" + x[i:]
    j = x.index("      <LinkRequests>\n") + len("      <LinkRequests>\n")  # the screen's own bindings: the first
    x = x[:j] + """        <Item>
          <MemberPath>
            <PathType>PATH_LOCAL</PathType>
            <Path>BehaviorSet.Behaviors.exampleOpen.Enabled</Path>
          </MemberPath>
          <BindingSetup>
            <PathType>PATH_ABSOLUTE</PathType>
            <Path>%s</Path>
          </BindingSetup>
        </Item>
""" % FOCUS + x[j:]
    # The game's name pill shows names of its own apps only: ours is a copy of it with a fixed text.
    a = x.index('          <Item type="rage__fwuiGrid">', once(x, "<Name>WPAN_AppList</Name>"))
    b = x.index("\n          </Item>\n", once(x, "<Name>TXT_AppName</Name>")) + len("\n          </Item>\n")
    pill = x[a:b]
    for old, new in (("UiHomeScreenApp._showAppName", FOCUS), ("<Name>GRD_AppName</Name>", "<Name>GRD_ExampleName</Name>"),
                     ("RECT_AppNameBG", "RECT_ExampleNameBG"),
                     ("<Name>TXT_AppName</Name>", "<Name>TXT_ExampleName</Name>\n                <RawText>%s</RawText>" % NAME)):
        once(pill, old)
        pill = pill.replace(old, new)
    i = pill.index("                <BindingSet>", pill.index('<Item type="UIText">'))
    j = pill.index("                </BindingSet>\n", i) + len("                </BindingSet>\n")
    pill = pill[:i] + pill[j:]  # no binding to the game's label
    open(dst, "w", encoding="utf-8").write(x[:b] + pill + x[b:])


def screen(src, dst):
    """The sandbox screen with a title of ours, and Back as the flow link home."""
    x = open(src, encoding="utf-8").read()
    # The stock Back sends the script event EXIT. The phone script does not know our app is open, so it would close
    # the whole phone. (Never send its ACCEPT either: the phone then opens no app until the game restarts.)
    old = """          <ScriptEventOp>
            <EventChannel>CELLPHONE</EventChannel>
            <HashParameter>EXIT</HashParameter>
          </ScriptEventOp>
"""
    once(x, old)
    x = x.replace(old, """          <FlowOp>
            <Link>exit_app</Link>
          </FlowOp>
""")
    i = x.rindex("            <BindingSet>", 0, once(x, "<Name>TXT_Header</Name>"))
    j = x.index("            </BindingSet>\n", i) + len("            </BindingSet>\n")
    assert "UiSandboxApp._screenNameDebugString" in x[i:j]
    x = x[:i] + x[j:]
    x = x.replace("<Name>TXT_Header</Name>", "<Name>TXT_Header</Name>\n            <RawText>%s app</RawText>" % NAME)
    open(dst, "w", encoding="utf-8").write(x)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    if os.path.abspath(sys.argv[1]) == os.path.abspath(sys.argv[2]):
        sys.exit("<mod> must not be <ui>: the stock files would be overwritten")
    # vicerpf 0.3.4 and later write the archive and files by their names; older ones by hash. The mod keeps the layout.
    names = {LAUNCHER: NAMED_LAUNCHER, HOME: NAMED_HOME, SCREEN: NAMED_SCREEN}
    named = os.path.isdir(os.path.join(sys.argv[1], NAMED_ARCHIVE))
    archive = NAMED_ARCHIVE if named else ARCHIVE
    src, dst = os.path.join(sys.argv[1], archive), os.path.join(sys.argv[2], archive)
    for name, make in ((LAUNCHER, launcher), (HOME, home_screen), (SCREEN, screen)):
        file = names[name] if named else name
        os.makedirs(os.path.dirname(os.path.join(dst, file)), exist_ok=True)
        try:
            make(os.path.join(src, file), os.path.join(dst, file))
        except (AssertionError, ValueError, StopIteration) as e:  # a place to edit is missing: another game build?
            sys.exit(f"{name}: not as this script expects (another game build?): {e or 'a place to edit is missing'}")
        print("wrote", os.path.join(dst, file))
