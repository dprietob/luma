#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Genera el sitio de documentación de Luma (docs/index*.html).

Uso:  python3 tools/docs/build.py

Cada idioma tiene su archivo en tools/docs/content/<idioma>.py con:
  HERO, INTRO_TITLE, INTRO, SECTIONS  -> el manual
  SITE                                -> portada, instalación y textos del sitio

Marcas dentro de los textos:
  **negrita**   `código`   [[Ctrl+S]] (teclas)   (#id)enlace(/a)

Los estilos y el script comunes están en docs/assets/css/luma.css y
docs/assets/js/luma.js; las imágenes, en docs/assets/img.
"""
import datetime
import html
import importlib.util
import json
import re
import struct
import sys
from pathlib import Path

sys.dont_write_bytecode = True  # los textos son módulos: sin __pycache__ en el repositorio

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs"
CONTENT = Path(__file__).resolve().parent / "content"
BASE_URL = "https://dprietob.github.io/luma/"
REPO = "https://github.com/dprietob/luma"
FLATHUB = "https://flathub.org/apps/io.github.dprietob.luma"
AUTHOR = {"@type": "Person", "@id": BASE_URL + "#author", "name": "Daniel Prieto", "alternateName": "dprietob",
          "url": "https://github.com/dprietob", "sameAs": ["https://github.com/dprietob"]}

LANGS = [("en", "index.html"), ("es", "index.es.html"), ("de", "index.de.html"), ("fr", "index.fr.html"),
         ("it", "index.it.html"), ("nl", "index.nl.html"), ("pt", "index.pt.html")]

# Secciones del manual agrupadas en el índice lateral.
GROUPS = [
    ("start", ["empezar", "proyectos", "ventana", "barra"]),
    ("mix", ["pistas", "canales", "fx", "region", "presets"]),
    ("show", ["cues", "flujos", "funcion"]),
    ("connect", ["salidas", "control", "mesa"]),
    ("reference", ["preferencias", "atajos"]),
]


def cmake_version():
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    return re.search(r"project\(\s*\w+\s+VERSION\s+([\d.]+)", text).group(1)


VERSION = cmake_version()
TODAY = datetime.date.today().isoformat()
VERSION_SHORT = ".".join(VERSION.split(".")[:2])

# Iconos de trazo (24x24), dibujados para este sitio.
ICONS = {
    "tracks": '<path d="M6 4v16M12 4v16M18 4v16"/><rect x="4" y="13" width="4" height="3" rx="1"/>'
              '<rect x="10" y="7" width="4" height="3" rx="1"/><rect x="16" y="10" width="4" height="3" rx="1"/>',
    "go": '<circle cx="12" cy="12" r="9"/><path d="M10 8.5v7l5.5-3.5z"/>',
    "presets": '<rect x="4" y="4" width="7" height="7" rx="1.5"/><rect x="13" y="4" width="7" height="7" rx="1.5"/>'
               '<rect x="4" y="13" width="7" height="7" rx="1.5"/><rect x="13" y="13" width="7" height="7" rx="1.5"/>',
    "flows": '<circle cx="6" cy="6" r="2.5"/><circle cx="18" cy="12" r="2.5"/><circle cx="6" cy="18" r="2.5"/>'
             '<path d="M8.5 6h3a3 3 0 0 1 3 3v.5M8.5 18h3a3 3 0 0 0 3-3v-.5"/>',
    "fx": '<path d="M3 12h2l2-6 3 12 3-9 2 6 2-3h4"/>',
    "outputs": '<path d="M4 9v6h4l5 4V5L8 9z"/><path d="M16.5 8.5a5 5 0 0 1 0 7M19 6a8.5 8.5 0 0 1 0 12"/>',
    "remote": '<circle cx="12" cy="13" r="1.5"/><path d="M8.5 16.5a5 5 0 0 1 0-7M15.5 9.5a5 5 0 0 1 0 7'
              'M5.6 19.4a9 9 0 0 1 0-12.8M18.4 6.6a9 9 0 0 1 0 12.8"/>',
    "surface": '<rect x="3" y="5" width="18" height="14" rx="2"/><path d="M7 9v6M12 9v6M17 9v6"/>'
               '<path d="M6 12h2M11 10h2M16 13h2"/>',
    "globe": '<circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3a14 14 0 0 1 0 18M12 3a14 14 0 0 0 0 18"/>',
    "chevron": '<path d="m6 9 6 6 6-6"/>',
    "copy": '<rect x="9" y="9" width="11" height="11" rx="2"/><path d="M5 15V6a2 2 0 0 1 2-2h8"/>',
    "check": '<path d="m5 12 5 5 9-10"/>',
    "up": '<path d="M12 19V5M6 11l6-6 6 6"/>',
    "menu": '<path d="M4 7h16M4 12h16M4 17h16"/>',
    "download": '<path d="M12 4v11M7 10l5 5 5-5M5 20h14"/>',
    "book": '<path d="M4 5a2 2 0 0 1 2-2h13v16H6a2 2 0 0 0-2 2z"/><path d="M4 19a2 2 0 0 1 2-2h13"/>',
    "code": '<path d="m8 8-4 4 4 4M16 8l4 4-4 4M14 5l-4 14"/>',
    "external": '<path d="M14 4h6v6M20 4l-9 9M18 14v5a1 1 0 0 1-1 1H5a1 1 0 0 1-1-1V7a1 1 0 0 1 1-1h5"/>',
    "close": '<path d="M6 6l12 12M18 6 6 18"/>',
}


def icon(name, cls="ico"):
    return (f'<svg class="{cls}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" '
            f'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">{ICONS[name]}</svg>')


def png_size(name):
    with open(DOCS / "assets" / "img" / name, "rb") as f:
        data = f.read(24)
    return struct.unpack(">II", data[16:24])


def esc(text):
    return html.escape(text, quote=True)


def inline(text):
    text = html.escape(text, quote=False)
    text = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", text)
    text = re.sub(r"`(.+?)`", r"<code>\1</code>", text)
    text = re.sub(r"\[\[(.+?)\]\]", lambda m: '<span class="keys">' + "".join(
        f"<kbd>{k}</kbd>" if k != "+" else '<span class="plus">+</span>' for k in re.split(r"(\+)", m.group(1)))
        + "</span>", text)
    text = re.sub(r"\(#([a-z]+)\)", r'<a href="#\1">', text)
    return text.replace("(/a)", "</a>")


def render_blocks(blocks, site):
    out = []
    for i, b in enumerate(blocks):
        kind = b[0]
        if kind == "p":
            out.append(f"<p>{inline(b[1])}</p>")
        elif kind in ("ul", "ol"):
            out.append(f"<{kind}>" + "".join(f"<li>{inline(i)}</li>" for i in b[1]) + f"</{kind}>")
        elif kind == "h3":
            out.append(f"<h3>{inline(b[1])}</h3>")
        elif kind == "note":
            out.append(f'<aside class="callout"><span class="callout-bar"></span><div>{inline(b[1])}</div></aside>')
        elif kind == "img":
            _, src, alt, caption = b
            w, h = png_size(src)
            # Las capturas altas se muestran a 640 px de alto como mucho (el visor las amplía).
            shown = f' style="width:{round(w * 640 / h)}px"' if h > 640 else ""
            fig = (f'<figure class="shot{" shot-narrow" if w < 700 else ""}"><button class="shot-zoom" type="button" '
                   f'title="{esc(site["zoom"])}"><img src="assets/img/{src}" alt="{esc(alt)}" width="{w}" height="{h}"{shown} '
                   f'loading="lazy" decoding="async"></button><figcaption>{inline(caption)}</figcaption></figure>')
            # Capturas estrechas seguidas (paneles) van lado a lado.
            if w < 700 and out and out[-1].startswith('<div class="shots">'):
                out[-1] = out[-1][:-len("</div>")] + fig + "</div>"
            elif w < 700 and i + 1 < len(blocks) and blocks[i + 1][0] == "img" and png_size(blocks[i + 1][1])[0] < 700:
                out.append(f'<div class="shots">{fig}</div>')
            else:
                out.append(fig)
        elif kind == "table":
            head, rows = b[1], b[2]
            t = '<div class="table-wrap"><table><thead><tr>' + "".join(f"<th>{inline(h)}</th>" for h in head)
            t += "</tr></thead><tbody>"
            for r in rows:
                t += "<tr>" + "".join(f"<td>{inline(c)}</td>" for c in r) + "</tr>"
            out.append(t + "</tbody></table></div>")
        else:
            raise ValueError(f"bloque desconocido: {kind}")
    return "\n        ".join(out)


def load(lang):
    spec = importlib.util.spec_from_file_location(f"content_{lang}", CONTENT / f"{lang}.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def head(lang, page, c, s, langs):
    url = BASE_URL + page
    desc = esc(s["description"])
    alternates = "\n".join(f'<link rel="alternate" hreflang="{code}" href="{BASE_URL}{p}">' for code, p, _ in langs)
    locales = "\n".join(f'<meta property="og:locale:alternate" content="{ss["locale"]}">'
                        for code, _, ss in langs if code != lang)
    app = {
        "@type": "SoftwareApplication", "@id": BASE_URL + "#app", "name": "Luma",
        "description": s["description"], "url": url, "inLanguage": lang,
        "applicationCategory": "MultimediaApplication", "applicationSubCategory": "Audio mixer",
        "operatingSystem": "Linux", "softwareVersion": VERSION, "isAccessibleForFree": True,
        "softwareRequirements": "Linux (x86_64) with ALSA, PulseAudio, PipeWire or JACK",
        "downloadUrl": REPO + "/releases/latest", "installUrl": url + "#install", "softwareHelp": url + "#manual",
        "releaseNotes": REPO + "/blob/master/CHANGELOG.md",
        "image": BASE_URL + "assets/img/icon.png", "screenshot": BASE_URL + "assets/img/main.png",
        "featureList": [title for _, title, _ in s["features"]],
        "offers": {"@type": "Offer", "price": "0", "priceCurrency": "EUR"},
        "license": "https://www.gnu.org/licenses/gpl-3.0.html",
        "sameAs": [REPO, FLATHUB], "author": {"@id": AUTHOR["@id"]}}
    site = {"@type": "WebSite", "@id": BASE_URL + "#website", "name": "Luma", "url": BASE_URL,
            "inLanguage": [code for code, _, _ in langs], "publisher": {"@id": AUTHOR["@id"]}}
    webpage = {"@type": "WebPage", "@id": url, "url": url, "name": s["title"], "description": s["description"],
               "inLanguage": lang, "author": {"@id": AUTHOR["@id"]}, "isPartOf": {"@id": BASE_URL + "#website"}, "about": {"@id": BASE_URL + "#app"},
               "primaryImageOfPage": BASE_URL + "assets/img/social.png", "dateModified": TODAY}
    ld = json.dumps({"@context": "https://schema.org", "@graph": [site, webpage, app, AUTHOR]}, ensure_ascii=False)
    return f"""<!doctype html>
<html lang="{lang}">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{esc(s["title"])}</title>
<meta name="description" content="{desc}">
<meta name="author" content="{AUTHOR["name"]}">
<meta name="robots" content="index, follow">
<meta name="color-scheme" content="dark">
<meta name="theme-color" content="#0B0D10">
<link rel="icon" type="image/png" href="assets/img/icon.png">
<link rel="apple-touch-icon" href="assets/img/icon.png">
<link rel="canonical" href="{url}">
{alternates}
<link rel="alternate" hreflang="x-default" href="{BASE_URL}index.html">
<link rel="preload" href="assets/fonts/inter-latin-wght-normal.woff2" as="font" type="font/woff2" crossorigin>
<link rel="stylesheet" href="assets/css/luma.css?v={VERSION}">
<meta property="og:type" content="website">
<meta property="og:site_name" content="Luma">
<meta property="og:title" content="{esc(s["title"])}">
<meta property="og:description" content="{desc}">
<meta property="og:url" content="{url}">
<meta property="og:image" content="{BASE_URL}assets/img/social.png">
<meta property="og:image:type" content="image/png">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta property="og:image:alt" content="{esc(s["hero_alt"])}">
<meta property="og:locale" content="{s["locale"]}">
{locales}
<meta name="twitter:card" content="summary_large_image">
<meta name="twitter:title" content="{esc(s["title"])}">
<meta name="twitter:description" content="{desc}">
<meta name="twitter:image" content="{BASE_URL}assets/img/social.png">
<meta name="twitter:image:alt" content="{esc(s["hero_alt"])}">
<script type="application/ld+json">{ld}</script>
<script>document.documentElement.classList.add('js')</script>
</head>"""


def header(lang, page, s, langs):
    current = next(ss["language"] for code, _, ss in langs if code == lang)
    options = "\n".join(
        f'          <li><a href="{p}" hreflang="{code}" lang="{code}"'
        + (' aria-current="true"' if code == lang else "")
        + f'><span class="lang-code">{code.upper()}</span>{esc(ss["language"])}'
        + (icon("check", "ico ico-sm") if code == lang else "") + "</a></li>"
        for code, p, ss in langs)
    return f"""<a class="skip" href="#main">{esc(s["skip"])}</a>
<header class="topbar" id="top">
  <div class="topbar-inner">
    <a class="brand" href="{page}">
      <img src="assets/img/icon.png" alt="" width="30" height="30">
      <span class="brand-name">Luma</span>
      <span class="brand-ver">{VERSION_SHORT}</span>
    </a>
    <nav class="mainnav" id="mainnav" aria-label="{esc(s["menu"])}">
      <a href="#features">{esc(s["nav_features"])}</a>
      <a href="#workflow">{esc(s["nav_workflow"])}</a>
      <a href="#install">{esc(s["nav_install"])}</a>
      <a href="#manual">{esc(s["nav_manual"])}</a>
      <a class="nav-ext" href="{REPO}" target="_blank" rel="noopener">{icon("code", "ico ico-sm")}GitHub</a>
    </nav>
    <div class="topbar-tools">
      <details class="langmenu">
        <summary title="{esc(s["lang_label"])}: {esc(current)}">{icon("globe", "ico ico-sm")}<span class="sr-only">{esc(s["lang_label"])}: </span><span>{lang.upper()}</span>{icon("chevron", "ico ico-xs")}</summary>
        <ul class="langmenu-list">
{options}
        </ul>
      </details>
      <button class="navtoggle" type="button" aria-controls="mainnav" aria-expanded="false" aria-label="{esc(s["menu"])}">{icon("menu")}</button>
    </div>
  </div>
</header>"""


def hero(c, s):
    facts = "\n".join(f'      <div class="fact"><span class="fact-value">{esc(v)}</span>'
                      f'<span class="fact-label">{esc(label)}</span></div>' for v, label in s["facts"])
    return f"""<section class="hero">
  <div class="hero-glow" aria-hidden="true"></div>
  <div class="container hero-inner">
    <p class="eyebrow"><span class="dot"></span>{esc(s["eyebrow"])}</p>
    <h1>{esc(s["hero_title"])}</h1>
    <p class="lead">{esc(c.HERO)}</p>
    <div class="cta">
      <a class="btn btn-primary" href="#install">{icon("download", "ico ico-sm")}{esc(s["cta_install"])}</a>
      <a class="btn btn-secondary" href="#manual">{icon("book", "ico ico-sm")}{esc(s["cta_manual"])}</a>
    </div>
    <div class="window">
      <div class="window-bar" aria-hidden="true"><span></span><span></span><span></span><em>Luma</em></div>
      <img src="assets/img/main.png" alt="{esc(s["hero_alt"])}" width="1600" height="873" fetchpriority="high">
    </div>
    <div class="facts">
{facts}
    </div>
  </div>
</section>"""


def features(s):
    cards = "\n".join(f"""      <article class="card">
        <div class="card-icon">{icon(ic)}</div>
        <h3>{esc(title)}</h3>
        <p>{esc(text)}</p>
      </article>""" for ic, title, text in s["features"])
    return f"""<section class="band" id="features">
  <div class="container">
    <div class="section-head">
      <p class="kicker">{esc(s["features_kicker"])}</p>
      <h2>{esc(s["features_title"])}</h2>
      <p class="section-sub">{esc(s["features_sub"])}</p>
    </div>
    <div class="cards">
{cards}
    </div>
  </div>
</section>"""


def workflow(s):
    steps = "\n".join(f"""      <li class="step">
        <span class="step-num">0{n}</span>
        <h3>{esc(title)}</h3>
        <p>{esc(text)}</p>
      </li>""" for n, (title, text) in enumerate(s["workflow"], 1))
    return f"""<section class="band band-alt" id="workflow">
  <div class="container">
    <div class="section-head">
      <p class="kicker">{esc(s["workflow_kicker"])}</p>
      <h2>{esc(s["workflow_title"])}</h2>
    </div>
    <ol class="steps">
{steps}
    </ol>
  </div>
</section>"""


def install(s):
    tabs = []
    panels = []
    for n, (tid, label, text, cmd) in enumerate(s["install_tabs"]):
        sel = "true" if n == 0 else "false"
        tabindex = "" if n == 0 else ' tabindex="-1"'
        hidden = "" if n == 0 else " hidden"
        tabs.append(f'        <button class="tab" type="button" role="tab" id="tab-{tid}" aria-controls="panel-{tid}" '
                    f'aria-selected="{sel}"{tabindex}>{esc(label)}</button>')
        link = ""
        if tid == "flathub":
            link = f' <a href="{FLATHUB}" target="_blank" rel="noopener">flathub.org{icon("external", "ico ico-xs")}</a>'
        panels.append(f"""      <div class="tabpanel" role="tabpanel" id="panel-{tid}" aria-labelledby="tab-{tid}"{hidden}>
        <h3 class="tabpanel-title">{esc(label)}</h3>
        <p>{esc(text)}{link}</p>
        <div class="code"><pre><code>{esc(cmd)}</code></pre><button class="copy" type="button" data-copied="{esc(s["copied"])}">{icon("copy", "ico ico-sm")}<span>{esc(s["copy"])}</span></button></div>
      </div>""")
    return f"""<section class="band" id="install">
  <div class="container narrow">
    <div class="section-head">
      <p class="kicker">{esc(s["install_kicker"])}</p>
      <h2>{esc(s["install_title"])}</h2>
      <p class="section-sub">{esc(s["install_sub"])}</p>
    </div>
    <div class="installer">
      <div class="tabs" role="tablist" aria-label="{esc(s["install_title"])}">
{chr(10).join(tabs)}
      </div>
{chr(10).join(panels)}
    </div>
    <p class="install-links">
      <a href="{REPO}/releases/latest" target="_blank" rel="noopener">{esc(s["install_all"])}{icon("external", "ico ico-xs")}</a>
      <a href="{REPO}#building-from-source" target="_blank" rel="noopener">{esc(s["install_source"])}{icon("external", "ico ico-xs")}</a>
    </p>
  </div>
</section>"""


def manual(c, s):
    by_id = {sid: (n, title, blocks) for n, (sid, title, blocks) in enumerate(c.SECTIONS, 1)}
    grouped = [sid for _, ids in GROUPS for sid in ids]
    assert sorted(grouped) == sorted(by_id), "GROUPS no coincide con las secciones del manual"

    toc = [f'          <li><a href="#intro">{esc(c.INTRO_TITLE)}</a></li>']
    for gid, ids in GROUPS:
        toc.append(f'          <li class="toc-group">{esc(s["groups"][gid])}</li>')
        for sid in ids:
            n, title, _ = by_id[sid]
            toc.append(f'          <li><a href="#{sid}"><span class="toc-num">{n}</span>{esc(title)}</a></li>')

    def anchor(sid):
        return f'<a class="anchor" href="#{sid}" aria-label="{esc(s["anchor"])}">#</a>'

    parts = [f"""      <section class="doc" id="intro">
        <h2>{esc(c.INTRO_TITLE)}{anchor("intro")}</h2>
        {render_blocks([b for b in c.INTRO if b[0] != "img"], s)}
      </section>"""]
    for gid, ids in GROUPS:
        parts.append(f'      <p class="doc-group">{esc(s["groups"][gid])}</p>')
        for sid in ids:
            n, title, blocks = by_id[sid]
            parts.append(f"""      <section class="doc" id="{sid}">
        <h2><span class="doc-num">{n}</span>{esc(title)}{anchor(sid)}</h2>
        {render_blocks(blocks, s)}
      </section>""")

    return f"""<section class="band band-manual" id="manual">
  <div class="container">
    <div class="section-head">
      <p class="kicker">{esc(s["manual_kicker"])}</p>
      <h2>{esc(s["manual_title"])}</h2>
      <p class="section-sub">{esc(s["manual_sub"])}</p>
    </div>
    <div class="manual">
      <aside class="toc" aria-label="{esc(s["toc"])}">
        <details class="toc-box" open>
          <summary>{esc(s["toc"])}{icon("chevron", "ico ico-xs")}</summary>
          <ul>
{chr(10).join(toc)}
          </ul>
        </details>
      </aside>
      <article class="doc-body">
{chr(10).join(parts)}
      </article>
    </div>
  </div>
</section>"""


def footer(lang, s, langs):
    others = " ".join(f'<a href="{p}" hreflang="{code}" lang="{code}"'
                      + (' aria-current="true"' if code == lang else "") + f'>{esc(ss["language"])}</a>'
                      for code, p, ss in langs)
    return f"""<footer class="footer">
  <div class="container footer-grid">
    <div class="footer-brand">
      <div class="brand"><img src="assets/img/icon.png" alt="" width="30" height="30"><span class="brand-name">Luma</span><span class="brand-ver">{VERSION}</span></div>
      <p>{esc(s["footer_tagline"])}</p>
      <p class="muted">{esc(s["footer_license"])}</p>
    </div>
    <div>
      <h2 class="footer-title">{esc(s["footer_project"])}</h2>
      <ul>
        <li><a href="{REPO}" target="_blank" rel="noopener">{esc(s["footer_source"])}</a></li>
        <li><a href="{REPO}/releases" target="_blank" rel="noopener">{esc(s["footer_releases"])}</a></li>
        <li><a href="{REPO}/blob/master/CHANGELOG.md" target="_blank" rel="noopener">{esc(s["footer_changelog"])}</a></li>
        <li><a href="{REPO}/issues" target="_blank" rel="noopener">{esc(s["footer_issues"])}</a></li>
      </ul>
    </div>
    <div>
      <h2 class="footer-title">{esc(s["menu"])}</h2>
      <ul>
        <li><a href="#features">{esc(s["nav_features"])}</a></li>
        <li><a href="#install">{esc(s["nav_install"])}</a></li>
        <li><a href="#manual">{esc(s["nav_manual"])}</a></li>
      </ul>
    </div>
    <div>
      <h2 class="footer-title">{esc(s["lang_label"])}</h2>
      <p class="footer-langs">{others}</p>
    </div>
  </div>
</footer>
<a class="totop" href="#top" aria-label="{esc(s["top"])}" title="{esc(s["top"])}">{icon("up")}</a>
<div class="lightbox" hidden><button class="lightbox-close" type="button" aria-label="{esc(s["close"])}">{icon("close")}</button><img alt=""></div>
<script src="assets/js/luma.js?v={VERSION}" defer></script>"""


def sitemap(langs):
    alternates = "".join(f'\n    <xhtml:link rel="alternate" hreflang="{code}" href="{BASE_URL}{p}"/>' for code, p, _ in langs)
    alternates += f'\n    <xhtml:link rel="alternate" hreflang="x-default" href="{BASE_URL}index.html"/>'
    urls = "".join(f"""
  <url>
    <loc>{BASE_URL}{p}</loc>
    <lastmod>{TODAY}</lastmod>{alternates}
  </url>""" for _, p, _ in langs)
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9" xmlns:xhtml="http://www.w3.org/1999/xhtml">{urls}
</urlset>
"""


def not_found(langs):
    # GitHub Pages sirve esta página en cualquier dirección: las rutas van desde la raíz del sitio.
    root = "/" + BASE_URL.split("/", 3)[3]
    links = "\n".join(f'      <a href="{root}{p}" hreflang="{code}" lang="{code}">{esc(ss["language"])}</a>'
                      for code, p, ss in langs)
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Page not found · Luma</title>
<meta name="robots" content="noindex">
<meta name="theme-color" content="#0B0D10">
<link rel="icon" type="image/png" href="{root}assets/img/icon.png">
<link rel="stylesheet" href="{root}assets/css/luma.css?v={VERSION}">
<style>.nf {{ min-height: 100vh; display: grid; place-items: center; text-align: center; padding: 40px 20px; }}
.nf img {{ width: 72px; height: 72px; border-radius: 16px; margin: 0 auto 28px; }}
.nf h1 {{ font-size: 40px; margin-bottom: 12px; }} .nf p {{ color: var(--text-2); }}
.nf nav {{ display: flex; flex-wrap: wrap; justify-content: center; gap: 8px 18px; margin-top: 26px; }}</style>
</head>
<body>
  <main class="nf">
    <div>
      <img src="{root}assets/img/icon.png" alt="Luma">
      <p class="kicker">404</p>
      <h1>Page not found</h1>
      <p>The page you are looking for has moved or does not exist.</p>
      <nav aria-label="Language">
{links}
      </nav>
    </div>
  </main>
</body>
</html>
"""


def build():
    langs = []
    contents = {}
    for code, page in LANGS:
        mod = load(code)
        contents[code] = mod
        langs.append((code, page, mod.SITE))
    for code, page in LANGS:
        c = contents[code]
        s = c.SITE
        doc = "\n".join([
            head(code, page, c, s, langs),
            "<body>",
            header(code, page, s, langs),
            '<main id="main">',
            hero(c, s),
            features(s),
            workflow(s),
            install(s),
            manual(c, s),
            "</main>",
            footer(code, s, langs),
            "</body>",
            "</html>",
            "",
        ])
        (DOCS / page).write_text(doc, encoding="utf-8")
        print("escrito", DOCS / page)
    (DOCS / "sitemap.xml").write_text(sitemap(langs), encoding="utf-8")
    (DOCS / "404.html").write_text(not_found(langs), encoding="utf-8")
    print("escrito", DOCS / "sitemap.xml", "y", DOCS / "404.html")


if __name__ == "__main__":
    build()
