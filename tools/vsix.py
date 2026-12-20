# Packs vscode/ into a .vsix that VS Code installs ("Extensions: Install from VSIX..." or code --install-extension).
# A .vsix is a zip of the extension's files under extension/, with a manifest and a content-types file beside them.
#   python tools/vsix.py OUT.vsix VERSION    VERSION goes into the packed package.json and the manifest
import json
import pathlib
import sys
import zipfile
from xml.sax.saxutils import escape

root = pathlib.Path(__file__).resolve().parent.parent
src = root / "vscode"
# What the extension needs at run time: not its tests
FILES = ["package.json", "extension.js", "natives.json", "README.md", "lib/pipe.js", "lib/log.js", "lib/complete.js",
         "lib/scaffold.js", "templates/lua/main.lua", "templates/lua/manifest.ini", "templates/js/spawn-car.js"]


def main(out, version):
    pkg = json.loads((src / "package.json").read_text(encoding="utf-8"))
    pkg["version"] = version
    manifest = f"""<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011" xmlns:d="http://schemas.microsoft.com/developer/vsx-schema-design/2011">
  <Metadata>
    <Identity Language="en-US" Id="{pkg['name']}" Version="{pkg['version']}" Publisher="{pkg['publisher']}" />
    <DisplayName>{escape(pkg['displayName'])}</DisplayName>
    <Description xml:space="preserve">{escape(pkg['description'])}</Description>
    <Categories>{escape(','.join(pkg['categories']))}</Categories>
    <GalleryFlags>Public</GalleryFlags>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="{escape(pkg['engines']['vscode'])}" />
      <Property Id="Microsoft.VisualStudio.Code.ExtensionDependencies" Value="" />
      <Property Id="Microsoft.VisualStudio.Code.ExtensionPack" Value="" />
      <Property Id="Microsoft.VisualStudio.Code.ExtensionKind" Value="workspace" />
      <Property Id="Microsoft.VisualStudio.Services.Links.Source" Value="{escape(pkg['repository']['url'])}" />
    </Properties>
    <License>extension/LICENSE.txt</License>
  </Metadata>
  <Installation>
    <InstallationTarget Id="Microsoft.VisualStudio.Code" />
  </Installation>
  <Dependencies />
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true" />
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true" />
    <Asset Type="Microsoft.VisualStudio.Services.Content.License" Path="extension/LICENSE.txt" Addressable="true" />
  </Assets>
</PackageManifest>
"""
    types = """<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension=".json" ContentType="application/json" />
  <Default Extension=".js" ContentType="application/javascript" />
  <Default Extension=".md" ContentType="text/markdown" />
  <Default Extension=".txt" ContentType="text/plain" />
  <Default Extension=".lua" ContentType="text/plain" />
  <Default Extension=".ini" ContentType="text/plain" />
  <Default Extension=".vsixmanifest" ContentType="text/xml" />
</Types>
"""
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", types)
        z.writestr("extension.vsixmanifest", manifest)
        for f in FILES:
            if f == "package.json":
                z.writestr("extension/package.json", json.dumps(pkg, indent=2) + "\n")
            else:
                z.write(src / f, "extension/" + f)
        z.write(root / "LICENSE", "extension/LICENSE.txt")
    print(f"{out}: {pkg['name']} {pkg['version']}, {len(FILES) + 1} files")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: python tools/vsix.py OUT.vsix VERSION")
    main(sys.argv[1], sys.argv[2])
