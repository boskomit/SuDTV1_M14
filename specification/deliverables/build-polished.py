#!/usr/bin/env python3
"""Build the editorial PDF. Run from the repository root (Python 3 + requirements below).
Preserves the original UML drawings through the baseline generator; architecture figures are SVG.
Dependencies: node, markdown-it-py, weasyprint, pymupdf.
"""
from pathlib import Path
import html, re, subprocess, tempfile, math
import xml.etree.ElementTree as ET
import fitz
from markdown_it import MarkdownIt
from weasyprint import HTML

ROOT = Path(__file__).resolve().parents[2]
SPEC = ROOT / 'specification'
DEL = SPEC / 'deliverables'
REQ = SPEC / 'requirements'
OUT = DEL / 'M14-formal-specification-v1.0.0.pdf'
md = MarkdownIt('commonmark', {'html': False}).enable('table')

# The text of approved requirements is rendered directly from the Markdown source.
def render(s):
    return md.render(s)

def without_title(p):
    return re.sub(r'^# [^\n]+\n+', '', p.read_text(encoding='utf-8'), count=1)

def req_blocks(s):
    # Keep each requirement together where it fits; preserve its original wording.
    parts = re.split(r'(?=^### (?:FR|NFR|TR)-\d)|(?=^## )', s, flags=re.M)
    return ''.join(('<div class="requirement">'+render(p)+'</div>') if p.startswith('### ') else render(p) for p in parts if p.strip())

CHAPTERS = [('scope','1. Scope and reading guide'),('us','2. User stories'),('hlr','3. High-level requirements'),('fr','4. Functional requirements'),('nfr','5. Non-functional requirements'),('tr','6. Technical requirements'),('design','7. System design'),('architecture','7.1 Architecture diagrams'),('uml','7.2 UML and interaction diagrams'),('verify','8. Verification plan'),('implementation','9. Implementation and outstanding decisions')]
CAPTIONS = [
('System context','The production and consumption sides communicate through separate metadata, playback-control and media-delivery paths.'),
('Production architecture','The head-end prepares aligned media variants and publishes the simulated broadcast through the streaming and metadata services.'),
('Consumption architecture','The receiver separates reception, processing and presentation from viewer interaction.'),
('Software architecture stack','The portable DTV middleware is separated from Android integration and platform-specific services.'),
('Android TV / TIF architecture','The custom Live TV application interacts with the registered IPTV input through the Android TV framework.'),
('Media signal path','MPEG-TS is transported over RTP and processed in separate playback and project-owned parsing branches.'),
('Metadata path','REST service information and EPG are distinct from PAT/PMT signalling in the received transport stream.'),
('Control path','User commands travel toward the playback controller, with asynchronous state and events returned to the application.'),
('Filter graph','The media-processing platform connects reception, demultiplexing, decoding and synchronized presentation.'),
('Producer–consumer model','Bounded buffers separate media reception from playback and independent PSI processing.'),
('Rewind and quality switching','The common content timeline supports confirmed rewind, quality changes and return to live.'),
('Deployment architecture','The two server processes and Android TV receiver communicate through the documented protocol boundaries.')]
UML = [('7.4 Channel selection','Channel selection'),('7.5 Rewind','Rewind'),('7.6 Quality switching and Go Live','Quality switching and Go Live'),('7.7 Metadata projection','Metadata projection'),('7.8 State machine and recovery','State machine and recovery'),('7.9 Session release','Session release')]
CSS = '''
@page { size: A4; margin: 20mm 18mm 18mm; font-family: "DejaVu Sans", sans-serif; @top-left { content: "M14 / BROADBAND MANAGED IPTV RECEIVER"; font-size: 8pt; color: #39536b; font-weight: bold; border-bottom: 0.5pt solid #b6c4d0; padding-bottom: 2mm; } @top-right { content: string(chapter); font-size: 8pt; color: #526578; border-bottom: 0.5pt solid #b6c4d0; padding-bottom: 2mm; } @bottom-left { content: "Group V  /  v1.0.0 editorial revision"; font-size: 8pt; color: #526578; border-top: 0.5pt solid #b6c4d0; padding-top: 2mm; } @bottom-right { content: counter(page); font-size: 8pt; color: #526578; border-top: 0.5pt solid #b6c4d0; padding-top: 2mm; } }
@page wide { size: A4 landscape; margin: 19mm 18mm 17mm; }
@page cover { @top-left {content:none;border:none} @top-right {content:none;border:none} @bottom-left {content:none;border:none} @bottom-right {content:none;border:none} }
* { box-sizing: border-box; }
body { font: 10pt/1.36 "DejaVu Sans", sans-serif; color: #182b3b; }
h1,h2,h3,h4 { color:#123c61; line-height:1.25; break-after:avoid; }
h1 { font-size: 21pt; margin:0 0 5mm; font-weight:700; string-set:chapter content(); }
h2 { font-size: 14pt; margin:5mm 0 2.5mm; border-bottom: .6pt solid #d6e0e7; padding-bottom:1.2mm; }
h3 { font-size: 11.5pt; margin:3mm 0 1.8mm; }
h4 {font-size:10.5pt;margin:3mm 0 1mm;}
p { margin: 0 0 2.1mm; orphans:3; widows:3; }
ul,ol { margin:1mm 0 3mm; padding-left:5.5mm; }
li { margin:0 0 1.2mm; }
strong {font-weight:700;}
a {color:#14557e;text-decoration:none;overflow-wrap:anywhere;}
code {font: 9pt "DejaVu Sans Mono", monospace; overflow-wrap:anywhere;}
pre {white-space:pre-wrap;overflow-wrap:anywhere;font-size:8.5pt;background:#f1f4f7;padding:3mm;}
table {width:100%;border-collapse:collapse;font-size:9pt;line-height:1.35;margin:2mm 0 4mm;table-layout:fixed;}
th {background:#173a59;color:#fff;text-align:left;font-weight:bold;}
th,td {padding:2mm;vertical-align:top;border:0.5pt solid #c9d5df;overflow-wrap:anywhere;}
tr {break-inside:avoid;} tbody tr:nth-child(even) {background:#f3f6f8;}
#us table th:first-child,#hlr table th:first-child {width:14%;}
#hlr table th:nth-child(2){width:44%;} #hlr table th:nth-child(3){width:16%;}
#tr table th:first-child{width:33%;}
.chapter {break-before:page;}
.requirement {break-inside:avoid; margin-bottom:2.8mm;}
.requirement h3 {border-top:0.5pt solid #dae3e9;padding-top:1.5mm;}
.requirement p:has(strong:only-child) {margin-bottom:1mm;font-size:9.4pt;}
.requirement p:has(strong:first-child) {overflow-wrap:anywhere;}
.cover {page:cover; height:249mm; padding-top:35mm; break-after:page;}
.kicker {font-size:10pt; letter-spacing:1.3pt; color:#34678d;font-weight:bold;}
.cover h1 {font-size:35pt;line-height:1.05;margin-top:6mm;}
.cover .sub {font-size:19pt;color:#365b78;line-height:1.2;}
.cover .rule {height:2pt;background:#34678d;margin:11mm 0 8mm;}
.cover .authors {margin-top:8mm;font-size:11pt;line-height:1.8;}
.small {font-size:9pt;color:#506377;}
.contents {break-after:page;}
.contents li {list-style:none;margin-bottom:3.5mm;border-bottom:0.5pt solid #dbe4eb;padding-bottom:1.7mm;}
.contents ul {padding:0;}
.contents a {color:#182b3b;}
.contents a::after {content:leader('.') target-counter(attr(href), page);color:#526578;}
.figure-page {break-before:page;}
.figure-page.wide {page:wide;}
.figure-page h1 {font-size:18pt;margin-bottom:3mm;}
.figure-page h1.repeat {bookmark-level:none;}
.figure-page h2 {font-size:13pt;margin:0 0 4mm;border:0;}
figure {margin:0;break-inside:avoid;}
figure img {display:block;max-width:100%;width:100%;height:auto;max-height:205mm;object-fit:contain;margin:0 auto;}
.wide figure img {max-height:142mm;}
figcaption {font-size:9pt;line-height:1.38;color:#425569;margin-top:3mm;}
.uml figure img {max-height:190mm; width:auto;max-width:100%;}
.test-case {break-inside:avoid;margin-bottom:4mm;}
'''

with tempfile.TemporaryDirectory(prefix='m14-build-') as tmp:
    tmp=Path(tmp)
    baseline=tmp/'baseline.pdf'
    subprocess.run(['node',str(DEL/'build-formal.mjs'),str(baseline)],cwd=ROOT,check=True)
    old=fitz.open(baseline)
    uml_svgs={}
    for key,title in UML:
        pages=[p for p in old if key in p.get_text().splitlines()[:3]]
        assert len(pages)==1,(key,len(pages))
        p=pages[0]
        # Keep original diagram and its note, excluding previous document header/footer.
        p.set_cropbox(fitz.Rect(45,115,550,775))
        path=tmp/(re.sub(r'[^a-z]+','-',title.lower())+'.svg')
        path.write_text(p.get_svg_image(text_as_path=True),encoding='utf-8')
        uml_svgs[key]=path

    def normalize_svg(source, target):
        # Some PDF renderers do not support SVG 2 auto-start-reverse.
        # Replace marker arrowheads with equivalent vector polygons for correct direction.
        ns='http://www.w3.org/2000/svg'
        ET.register_namespace('', ns)
        tree=ET.parse(source); root=tree.getroot()
        for parent in list(root.iter()):
            for elem in list(parent):
                if not ('marker-end' in elem.attrib or 'marker-start' in elem.attrib):
                    continue
                tag=elem.tag.split('}')[-1]
                if tag=='polyline':
                    vals=[float(v) for v in re.findall(r'-?[0-9]+(?:\.[0-9]+)?',elem.get('points',''))]
                    pts=list(zip(vals[::2],vals[1::2]))
                elif tag=='path':
                    tokens=re.findall(r'[MHVL]|-?[0-9]+(?:\.[0-9]+)?',elem.get('d',''))
                    pts=[]; k=0
                    while k<len(tokens):
                        op=tokens[k];k+=1
                        if op in ('M','L'):
                            pts.append((float(tokens[k]),float(tokens[k+1])));k+=2
                        elif op=='H':
                            pts.append((float(tokens[k]),pts[-1][1]));k+=1
                        elif op=='V':
                            pts.append((pts[-1][0],float(tokens[k])));k+=1
                        else: raise ValueError((source,op))
                else: raise ValueError((source,tag))
                stroke=elem.get('stroke','#e2e8f0'); width=float(elem.get('stroke-width','1'))
                for attr,start in [('marker-start',True),('marker-end',False)]:
                    if attr not in elem.attrib: continue
                    del elem.attrib[attr]
                    x,y=pts[0] if start else pts[-1]
                    bx,by=pts[1] if start else pts[-2]
                    dx,dy=x-bx,y-by; norm=math.hypot(dx,dy)
                    if norm==0: continue
                    ux,uy=dx/norm,dy/norm
                    tip=(x+width*ux,y+width*uy)
                    a=(x-6*width*ux-3.5*width*uy,y-6*width*uy+3.5*width*ux)
                    b=(x-6*width*ux+3.5*width*uy,y-6*width*uy-3.5*width*ux)
                    poly=ET.Element('{'+ns+'}polygon',{'points':' '.join(f'{u:.3f},{v:.3f}' for u,v in (tip,a,b)),'fill':stroke})
                    parent.insert(list(parent).index(elem)+1,poly)
        tree.write(target,encoding='utf-8',xml_declaration=True)

    def chapter(cid,body):
        title=dict(CHAPTERS)[cid]
        return f'<section class="chapter" id="{cid}"><h1>{title}</h1>{body}</section>'
    chunks=['<section class="cover"><div class="kicker">FACULTY OF TECHNICAL SCIENCES / DIGITAL TELEVISION SYSTEMS 1</div><h1>M14<br>Broadband Managed IPTV Receiver</h1><div class="sub">Rewind and quality selection</div><div class="rule"></div><h2>Formal technical specification</h2><p>Group V · v1.0.0 · Editorial revision, 2 December 2026</p><div class="authors">Boško Mitrović — RA48/2023<br>Pavle Maksimović — RA49/2023<br>Aljoša Špika — RA55/2023</div><p class="small" style="margin-top:14mm">Approved requirement baseline of 28 November 2026. This edition improves readability and architectural presentation; it does not revise the approved behavior or assert new verification results.</p></section>']
    chunks.append('<section class="contents"><h1>Contents</h1><ul>'+''.join(f'<li><a href="#{cid}">{title}</a></li>' for cid,title in CHAPTERS)+'</ul></section>')
    chunks.append(chapter('scope',render('M14 provides channel selection, selected-service programme guide, keyboard controls and audio, confirmed rewind in 30-second increments, manual quality switching, delay indication and return to live. Production side consists of two independent simulated servers. The receiver parses PAT/PMT from actual received MPEG-TS over RTP.\n\nAndroid TV + TIF, Kotlin application, C++17 middleware and streaming server, RTSP control and server-side seeking, GStreamer media adapter, cyclic broadcast timeline. Sources: original M14 task, instructor project instructions, lectures 3–7, and approved team decision log.\n\nThis document presents the approved requirements, system design and verification plan. The original detailed technical requirements remain normative in `specification/requirements/technical-baseline-reference.md`. The design and test plan retain their baseline wording; planned test statuses are not a current implementation or execution report. Implementation evidence is maintained separately in the repository.')))
    chunks.append(chapter('us',render(without_title(REQ/'01-user-stories.md'))))
    chunks.append(chapter('hlr',render(without_title(REQ/'02-high-level-requirements.md'))))
    chunks.append(chapter('fr',req_blocks(without_title(REQ/'03-functional-requirements.md'))))
    chunks.append(chapter('nfr',req_blocks(without_title(REQ/'04-non-functional-requirements.md'))))
    chunks.append(chapter('tr',req_blocks(without_title(REQ/'05-technical-requirements.md'))))
    design=(SPEC/'design/01-design-specification.md').read_text(encoding='utf-8')
    # Same design sections as the original consolidated PDF; modular design is unchanged.
    sections=re.split(r'(?=^## )',design,flags=re.M)
    selected=[s for s in sections if re.match(r'^## (1\.|4\.|5\.|7\.|8\.)',s)]
    chunks.append(chapter('design',render('The following design overview retains the approved modular design sections. The twelve architecture figures are a conceptual view of the project; the existing UML and interaction diagrams follow. Detailed component contracts remain in the separate Design Specification.\n\n'+''.join(selected))))
    svgs=sorted((SPEC/'design/diagrams/architecture').glob('*.svg'))
    assert len(svgs)==12
    for i,(path,(title,note)) in enumerate(zip(svgs,CAPTIONS),1):
        el=ET.parse(path).getroot(); w,h=map(float,el.attrib['viewBox'].split()[2:]); wide=w/h>1.2
        head='<h1>7.1 Architecture diagrams</h1>' if i==1 else '<h1 class="repeat">7.1 Architecture diagrams</h1>'
        normalized=tmp/path.name
        normalize_svg(path,normalized)
        chunks.append(f'<section class="figure-page {"wide" if wide else ""}" {"id=architecture" if i==1 else ""}>{head}<h2>{i:02d} — {html.escape(title)}</h2><figure><img src="{normalized.as_uri()}"><figcaption><b>Figure {i}.</b> {html.escape(note)}</figcaption></figure></section>')
    for i,(key,title) in enumerate(UML,13):
        head='<h1>7.2 UML and interaction diagrams</h1>' if i==13 else '<h1 class="repeat">7.2 UML and interaction diagrams</h1>'
        chunks.append(f'<section class="figure-page uml" {"id=uml" if i==13 else ""}>{head}<h2>{html.escape(title)}</h2><figure><img src="{uml_svgs[key].as_uri()}"><figcaption><b>Figure {i}.</b> {html.escape(title)} (retained baseline diagram).</figcaption></figure></section>')
    tests=without_title(SPEC/'verification/01-test-specification.md')
    blocks=re.split(r'(?=^## TC-)',tests,flags=re.M)
    chunks.append(chapter('verify',render('This section preserves the planned verification baseline. Actual execution results are tracked separately; this document does not report current pass/fail outcomes.\n\n'+blocks[0])+''.join('<div class="test-case">'+render(b)+'</div>' for b in blocks[1:])))
    chunks.append(chapter('implementation',render('Implementation order in the approved baseline: environment and TIF feasibility; MP2T and actual render timing; server seek/remux and cyclic continuity; portable C++ core and PSI tests; metadata/cache/provider; native playback and custom UI; acceptance and stability verification. The coding-agent handoff contains the detailed roadmap and contracts.\n\nThe approved metadata profile is Python/FastAPI primary, with C++17 as a conditional alternative if required by the instructor. Only one implementation is required. Exact runtime image, ABI and library versions are subject to verification. This specification is not execution evidence.')))
    source='<!doctype html><html lang="en"><head><meta charset="utf-8"><title>M14 — Formal technical specification</title><style>'+CSS+'</style></head><body>'+''.join(chunks)+'</body></html>'
    HTML(string=source,base_url=str(SPEC)).write_pdf(str(OUT))
    pdf=fitz.open(OUT)
    print(f'{OUT}: {len(pdf)} pages')
