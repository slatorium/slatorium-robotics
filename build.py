#!/usr/bin/env python3
"""Build the static GitHub Pages site from the README files in the repo.

Usage: python3 build.py <repo_dir>
Writes index.html next to each README.md, robots/bom.html, assets/site.css,
downloads/*.zip and .nojekyll. Re-run after editing any README.
"""
import html, os, re, sys, zipfile
from pathlib import Path
import markdown

ROOT = Path(sys.argv[1]).resolve()
SITE = "Slatorium Robotics"
YOUTUBE = "https://www.youtube.com/@slatorium"
REPO_URL = "https://github.com/slatorium/slatorium-robotics"

PAGES = [  # (source, output, title, project folder for file list / zip, zip name)
    ("README.md", "index.html", "Home", None, None),
    ("licensing.md", "licensing.html", "Licensing and credit", None, None),
    ("wokwi-parts/README.md", "wokwi-parts/index.html", "Custom Wokwi Parts", "wokwi-parts", "wokwi-parts"),
    ("isaac-sim/README.md", "isaac-sim/index.html", "Isaac Sim 6.2 Arm", "isaac-sim", "isaac-sim"),
]
NAV = [("index.html", "Home"), ("wokwi-parts/index.html", "Wokwi Parts"), ("isaac-sim/index.html", "Isaac Sim")]
GENERATED = {p[1] for p in PAGES}
SKIP_FILES = {".nojekyll", "build.py", "LICENSE", "LICENSE-docs.md"}


def slugify(value, sep="-"):
    """GitHub-style heading anchors, so links work on GitHub and on the site."""
    v = re.sub(r"<[^>]+>", "", value).strip().lower()
    v = re.sub(r"[^\w\- ]", "", v)
    return v.replace(" ", "-")


def rel(from_file, to_file):
    return os.path.relpath(ROOT / to_file, (ROOT / from_file).parent).replace(os.sep, "/")


def fix_links(body, out):
    def sub(m):
        attr, url = m.group(1), m.group(2)
        if re.match(r"^(https?:|mailto:|#|data:)", url):
            return m.group(0)
        path, _, frag = url.partition("#")
        if path.endswith("README.md"):
            path = path[:-9] + "index.html"
        elif path.endswith("BOM.md"):
            path = path[:-6] + "bom.html"
        elif path.endswith("/") or path in ("", ".", ".."):
            if path:
                path = path.rstrip("/") + "/index.html"
        new = path + ("#" + frag if frag else "")
        return f'{attr}="{new}"'
    return re.sub(r'(href|src)="([^"]*)"', sub, body)


def human_size(n):
    if n < 1024:
        return f"{n} B"
    if n < 1048576:
        return f"{n/1024:.1f} KB"
    return f"{n/1048576:.1f} MB"


def project_files(folder):
    out = []
    for p in sorted((ROOT / folder).rglob("*")):
        r = p.relative_to(ROOT).as_posix()
        if p.is_file() and r not in GENERATED and p.name not in SKIP_FILES and p.suffix != ".md":
            out.append(r)
    return out


def files_block(out, folder, zipname):
    files = project_files(folder)
    if not files:
        return ""
    rows = []
    for f in files:
        sub = Path(f).relative_to(folder).as_posix()
        link = rel(out, f)
        gh = f' · <a href="{REPO_URL}/blob/main/{f}">view</a>' if REPO_URL else ""
        rows.append(f'<tr><td><a href="{html.escape(link)}"><code>{html.escape(sub)}</code></a>{gh}</td>'
                    f'<td class="size">{human_size((ROOT / f).stat().st_size)}</td></tr>')
    z = ""
    if zipname:
        z = f'<a class="button" href="{rel(out, "downloads/" + zipname + ".zip")}">Download all ({zipname}.zip)</a>'
    return (f'<section class="files"><h2 id="files">Files</h2>{z}'
            f'<table><thead><tr><th>File</th><th>Size</th></tr></thead><tbody>{"".join(rows)}</tbody></table></section>')


def toc(md_obj, files=False):
    items = [t for t in md_obj.toc_tokens]
    flat = []
    for t in items:
        if t["level"] == 1:
            flat.extend(t["children"])
        else:
            flat.append(t)
    flat = [t for t in flat if t["level"] == 2]
    if len(flat) < 3:
        return ""
    lis = "".join(f'<li><a href="#{t["id"]}">{html.escape(html.unescape(t["name"]))}</a></li>' for t in flat)
    if files:
        lis += '<li><a href="#files">Files</a></li>'
    return f'<nav class="toc" aria-label="On this page"><div class="toc-title">On this page</div><ol>{lis}</ol></nav>'


def page(src, out, title, folder, zipname):
    text = (ROOT / src).read_text(encoding="utf-8")
    md = markdown.Markdown(extensions=["tables", "fenced_code", "toc", "sane_lists", "attr_list"],
                           extension_configs={"toc": {"slugify": slugify}})
    body = md.convert(text)
    body = re.sub(r"<table>", '<div class="table-wrap"><table>', body)
    body = re.sub(r"</table>", "</table></div>", body)
    body = re.sub(r'<p><img alt="([^"]*)" src="([^"]+)" ?/?></p>',
                  r'<figure><a href="\2"><img alt="\1" src="\2" loading="lazy"></a><figcaption>\1</figcaption></figure>', body)
    body = re.sub(r"<thead>\s*<tr>(?:\s*<th>\s*</th>)+\s*</tr>\s*</thead>", "", body)
    body = fix_links(body, out)
    if folder:
        body += files_block(out, folder, zipname)
    links = []
    for h, n in NAV:
        cur = h == out or (h != "index.html" and out.startswith(h.rsplit("/", 1)[0] + "/"))
        links.append(f'<a href="{rel(out, h)}"' + (' aria-current="page"' if cur else '') + f'>{n}</a>')
    nav = "".join(links)
    css = rel(out, "assets/site.css")
    t = toc(md, bool(folder))
    full_title = SITE if title == "Home" else f"{title} · {SITE}"
    home = rel(out, "index.html")
    return f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{html.escape(full_title)}</title>
<link rel="stylesheet" href="{css}">
</head>
<body>
<header class="site">
  <div class="bar">
    <a class="brand" href="{home}">{SITE}</a>
    <nav class="main">{nav}<a class="yt" href="{REPO_URL}">GitHub ↗</a><a class="yt" href="{YOUTUBE}">YouTube ↗</a></nav>
  </div>
</header>
<div class="layout{' has-toc' if t else ''}">
  {t}
  <main class="content">
{body}
  </main>
</div>
<footer class="site"><div class="bar">Made for the <a href="{YOUTUBE}">Slatorium</a> channel. Code: MIT · Docs: CC BY 4.0 · <a href="{rel(out, "licensing.html")}">Licensing and credit</a>. Hardware is built at your own risk: check every connection with a meter before power-up.</div></footer>
</body>
</html>
"""


def build_zip(folder, name):
    (ROOT / "downloads").mkdir(exist_ok=True)
    zp = ROOT / "downloads" / f"{name}.zip"
    with zipfile.ZipFile(zp, "w", zipfile.ZIP_DEFLATED) as z:
        for p in sorted((ROOT / folder).rglob("*")):
            r = p.relative_to(ROOT).as_posix()
            if p.is_file() and r not in GENERATED:
                z.write(p, f"{name}/" + p.relative_to(ROOT / folder).as_posix())
        for lic in ("LICENSE", "LICENSE-docs.md"):
            if (ROOT / lic).exists():
                z.write(ROOT / lic, f"{name}/{lic}")


def main():
    for src, out, title, folder, zipname in PAGES:
        if zipname:
            build_zip(folder, zipname)
    for src, out, title, folder, zipname in PAGES:
        (ROOT / out).write_text(page(src, out, title, folder, zipname), encoding="utf-8")
        print("wrote", out)
    (ROOT / ".nojekyll").write_text("")


if __name__ == "__main__":
    main()
