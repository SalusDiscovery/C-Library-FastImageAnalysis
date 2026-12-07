#!/usr/bin/env node
/**
 * build_pdf.mjs
 *
 * Converts docs/METHODS_AND_ARCHITECTURE.md into a crisp, publication-grade HTML document
 * (with clean math formatting, grouped-row tables, and embedded vector/PNG figures) and
 * renders docs/METHODS_AND_ARCHITECTURE.pdf via headless Google Chrome.
 *
 * Zero external npm dependencies.
 */

import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const ROOT = path.resolve(__dirname, '../..');

const CHROME = '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';

const DEFAULT_DOCS = [
  {
    mdPath: path.join(ROOT, 'docs/METHODS_AND_ARCHITECTURE.md'),
    title: 'C-Library-FastImageAnalysis — Analytical Methods & Architecture',
    footerLabel: 'C-Library-FastImageAnalysis (fia) • Living Methods & Architecture Reference'
  },
  {
    mdPath: path.join(ROOT, 'docs/CHROME_EXTENSION_GUIDE.md'),
    title: 'FIA LFA Phone Capture — Chrome Extension User & Parameter Guide',
    footerLabel: 'FIA LFA Phone Capture • Chrome Extension User & Parameter Guide'
  }
];

function esc(s) {
  return String(s)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;');
}

/**
 * Find matching closing brace starting from an opening '{' at openIdx.
 */
function findMatchingBrace(s, openIdx) {
  let depth = 0;
  for (let i = openIdx; i < s.length; i++) {
    if (s[i] === '\\') { i++; continue; }
    if (s[i] === '{') depth++;
    else if (s[i] === '}') {
      depth--;
      if (depth === 0) return i;
    }
  }
  return -1;
}

/**
 * Replace a LaTeX macro taking 1 or 2 brace-delimited arguments (handles arbitrary nesting).
 */
function replaceMacro(s, macro, arity, fn) {
  let out = s;
  let guard = 0;
  while (guard++ < 200) {
    const idx = out.indexOf(macro);
    if (idx === -1) break;
    // Ensure macro name boundary (next char not a letter)
    const afterName = idx + macro.length;
    if (afterName < out.length && /[A-Za-z]/.test(out[afterName])) {
      // Skip past this occurrence by splitting
      const head = out.slice(0, afterName);
      const tail = replaceMacro(out.slice(afterName), macro, arity, fn);
      return head + tail;
    }
    let cur = afterName;
    while (cur < out.length && out[cur] === ' ') cur++;
    if (out[cur] !== '{') break;
    const end1 = findMatchingBrace(out, cur);
    if (end1 === -1) break;
    const arg1 = out.slice(cur + 1, end1);
    if (arity === 1) {
      out = out.slice(0, idx) + fn(arg1) + out.slice(end1 + 1);
    } else if (arity === 2) {
      let cur2 = end1 + 1;
      while (cur2 < out.length && out[cur2] === ' ') cur2++;
      if (out[cur2] !== '{') break;
      const end2 = findMatchingBrace(out, cur2);
      if (end2 === -1) break;
      const arg2 = out.slice(cur2 + 1, end2);
      out = out.slice(0, idx) + fn(arg1, arg2) + out.slice(end2 + 1);
    } else if (arity === 'sub') {
      // Macro{arg1}_{arg2} (e.g., \underbrace{...}_{...})
      let cur2 = end1 + 1;
      while (cur2 < out.length && out[cur2] === ' ') cur2++;
      if (out[cur2] !== '_' || out[cur2 + 1] !== '{') break;
      const end2 = findMatchingBrace(out, cur2 + 1);
      if (end2 === -1) break;
      const arg2 = out.slice(cur2 + 2, end2);
      out = out.slice(0, idx) + fn(arg1, arg2) + out.slice(end2 + 1);
    }
  }
  return out;
}

/**
 * Convert LaTeX math snippets (inline $...$ and display $$...$$) into clean
 * publication HTML typography (zero external CDN/network dependency!).
 */
function renderMathHtml(tex, isNested = false) {
  let s = tex.trim();

  // Protect escaped literal braces, underscores, and percent first
  s = s.replace(/\\\{/g, '\u0001LBR\u0001');
  s = s.replace(/\\\}/g, '\u0001RBR\u0001');
  s = s.replace(/\\%/g, '%');
  s = s.replace(/\\_/g, '\u0001UND\u0001');

  // Piecewise cases (process inner cells recursively)
  s = s.replace(/\\begin\{cases\}([\s\S]*?)\\end\{cases\}/g, (_, body) => {
    const rows = body.trim().split(/\\\\/).map((r) => {
      const parts = r.split('&').map((p) => renderMathHtml(p.trim(), true));
      return `<tr><td>${parts[0] || ''}</td><td class="m-case-cond">${parts[1] || ''}</td></tr>`;
    }).join('');
    return `<span class="m-cases"><span class="m-brace">{</span><table>${rows}</table></span>`;
  });

  // Structural macros (balanced braces, recursive inside)
  s = replaceMacro(s, '\\underbrace', 'sub', (expr, lbl) =>
    `<span class="ubrace"><span class="ub-expr">${renderMathHtml(expr, true)}</span><span class="ub-lbl">${renderMathHtml(lbl, true)}</span></span>`
  );
  s = replaceMacro(s, '\\frac', 2, (num, den) =>
    `<span class="m-frac"><span class="m-num">${renderMathHtml(num, true)}</span><span class="m-den">${renderMathHtml(den, true)}</span></span>`
  );
  s = replaceMacro(s, '\\sqrt', 1, (inner) =>
    `&radic;<span class="m-rad">${renderMathHtml(inner, true)}</span>`
  );
  s = replaceMacro(s, '\\text', 1, (txt) =>
    `<span class="m-txt">${esc(txt.replace(/_/g, '\u0001UND\u0001'))}</span>`
  );
  s = replaceMacro(s, '\\mathbf', 1, (txt) =>
    `<strong>${renderMathHtml(txt, true)}</strong>`
  );
  s = replaceMacro(s, '\\mathcal', 1, (txt) =>
    `<em>${esc(txt)}</em>`
  );
  s = replaceMacro(s, '\\tilde', 1, (txt) =>
    `${renderMathHtml(txt, true)}&#x0303;`
  );
  s = replaceMacro(s, '\\bar', 1, (txt) =>
    `${renderMathHtml(txt, true)}&#x0304;`
  );

  // Operators with limits
  s = s.replace(/\\arg\\min_\{([^}]*)\}/g, (_, sub) => `<span class="m-op">argmin<sub>${renderMathHtml(sub, true)}</sub></span>`);
  s = s.replace(/\\sum_\{([^}]*)\}\^\{([^}]*)\}/g, (_, lo, hi) => `<span class="m-sum">&sum;<sub>${renderMathHtml(lo, true)}</sub><sup>${renderMathHtml(hi, true)}</sup></span>`);

  // Degree shortcut
  s = s.replace(/\^\{\\circ\}/g, '&deg;');
  s = s.replace(/\^\\circ(?![A-Za-z])/g, '&deg;');

  // Symbol replacements (strict letter-boundary lookahead, longest first!)
  const symMap = [
    [/\\Longrightarrow(?![A-Za-z])/g, '&rArr;'],
    [/\\rightarrow(?![A-Za-z])/g, '&rarr;'],
    [/\\varepsilon(?![A-Za-z])/g, '&epsilon;'],
    [/\\leftarrow(?![A-Za-z])/g, '&larr;'],
    [/\\lfloor(?![A-Za-z])/g, '&lfloor;'],
    [/\\rfloor(?![A-Za-z])/g, '&rfloor;'],
    [/\\approx(?![A-Za-z])/g, '&approx;'],
    [/\\lambda(?![A-Za-z])/g, '&lambda;'],
    [/\\propto(?![A-Za-z])/g, '&prop;'],
    [/\\qquad(?![A-Za-z])/g, '&emsp;&emsp;'],
    [/\\right(?![A-Za-z])/g, ''],
    [/\\sigma(?![A-Za-z])/g, '&sigma;'],
    [/\\theta(?![A-Za-z])/g, '&theta;'],
    [/\\delta(?![A-Za-z])/g, '&delta;'],
    [/\\Delta(?![A-Za-z])/g, '&Delta;'],
    [/\\alpha(?![A-Za-z])/g, '&alpha;'],
    [/\\Omega(?![A-Za-z])/g, '&Omega;'],
    [/\\infty(?![A-Za-z])/g, '&infin;'],
    [/\\times(?![A-Za-z])/g, '&times;'],
    [/\\beta(?![A-Za-z])/g, '&beta;'],
    [/\\tau(?![A-Za-z])/g, '&tau;'],
    [/\\left(?![A-Za-z])/g, ''],
    [/\\quad(?![A-Za-z])/g, '&emsp;'],
    [/\\cdot(?![A-Za-z])/g, '&middot;'],
    [/\\perp(?![A-Za-z])/g, '&perp;'],
    [/\\circ(?![A-Za-z])/g, '&deg;'],
    [/\\iff(?![A-Za-z])/g, '&hArr;'],
    [/\\neg(?![A-Za-z])/g, '&not;'],
    [/\\sim(?![A-Za-z])/g, '&sim;'],
    [/\\sum(?![A-Za-z])/g, '&sum;'],
    [/\\exp(?![A-Za-z])/g, 'exp'],
    [/\\max(?![A-Za-z])/g, 'max'],
    [/\\min(?![A-Za-z])/g, 'min'],
    [/\\log(?![A-Za-z])/g, 'log'],
    [/\\sin(?![A-Za-z])/g, 'sin'],
    [/\\cos(?![A-Za-z])/g, 'cos'],
    [/\\arg(?![A-Za-z])/g, 'arg'],
    [/\\mu(?![A-Za-z])/g, '&mu;'],
    [/\\pm(?![A-Za-z])/g, '&plusmn;'],
    [/\\ll(?![A-Za-z])/g, '&ll;'],
    [/\\gg(?![A-Za-z])/g, '&gg;'],
    [/\\le(?![A-Za-z])/g, '&le;'],
    [/\\ge(?![A-Za-z])/g, '&ge;'],
    [/\\in(?![A-Za-z])/g, '&isin;'],
    [/\\;/g, '&thinsp;'],
    [/\\,/g, '&thinsp;'],
    [/\\!/g, '']
  ];
  for (const [re, rep] of symMap) s = s.replace(re, rep);

  // Balanced-brace superscripts & subscripts
  let guard = 0;
  while (guard++ < 100) {
    const m = s.match(/([_^])\{/);
    if (!m) break;
    const pos = m.index;
    const end = findMatchingBrace(s, pos + 1);
    if (end === -1) break;
    const inner = s.slice(pos + 2, end);
    const tag = m[1] === '^' ? 'sup' : 'sub';
    s = s.slice(0, pos) + `<${tag}>${inner}</${tag}>` + s.slice(end + 1);
  }
  s = s.replace(/\^(&[A-Za-z]+;|[A-Za-z0-9*])/g, '<sup>$1</sup>');
  s = s.replace(/_(&[A-Za-z]+;|[A-Za-z0-9])/g, '<sub>$1</sub>');

  // Remove any remaining unescaped grouping braces; restore literal \{ \} \_ only at top level
  s = s.replace(/[{}]/g, '');
  if (!isNested) {
    s = s.replace(/\u0001LBR\u0001/g, '{');
    s = s.replace(/\u0001RBR\u0001/g, '}');
    s = s.replace(/\u0001UND\u0001/g, '_');
  }
  return s;
}

function renderInline(txt) {
  // Protect inline code first
  const codeSlots = [];
  let s = txt.replace(/`([^`]+)`/g, (_, code) => {
    codeSlots.push(`<code>${esc(code)}</code>`);
    return `\u0000CODE${codeSlots.length - 1}\u0000`;
  });

  // Protect inline math $...$
  const mathSlots = [];
  s = s.replace(/\$([^$]+)\$/g, (_, tex) => {
    mathSlots.push(`<span class="m-inline">${renderMathHtml(tex)}</span>`);
    return `\u0000MATH${mathSlots.length - 1}\u0000`;
  });

  s = esc(s);
  s = s.replace(/\*\*([^*]+)\*\*/g, '<strong>$1</strong>');
  s = s.replace(/\*([^*]+)\*/g, '<em>$1</em>');
  s = s.replace(/\[([^\]]+)\]\(([^)]+)\)/g, '<a href="$2">$1</a>');

  s = s.replace(/\u0000MATH(\d+)\u0000/g, (_, i) => mathSlots[Number(i)]);
  s = s.replace(/\u0000CODE(\d+)\u0000/g, (_, i) => codeSlots[Number(i)]);
  return s;
}

function markdownToHtml(md, mdDir) {
  const lines = md.replace(/\r\n/g, '\n').split('\n');
  const out = [];
  let i = 0;

  while (i < lines.length) {
    const line = lines[i];

    // Blank line
    if (!line.trim()) { i++; continue; }

    // Horizontal rule
    if (/^---+$/.test(line.trim())) {
      out.push('<hr/>');
      i++;
      continue;
    }

    // Fenced code block
    if (line.trim().startsWith('```')) {
      const lang = line.trim().slice(3).trim();
      const buf = [];
      i++;
      while (i < lines.length && !lines[i].trim().startsWith('```')) {
        buf.push(lines[i]);
        i++;
      }
      i++;
      out.push(`<pre class="code-block" data-lang="${esc(lang)}"><code>${esc(buf.join('\n'))}</code></pre>`);
      continue;
    }

    // Display math block $$ ... $$
    if (line.trim().startsWith('$$')) {
      let body = line.trim().slice(2);
      if (body.endsWith('$$')) {
        body = body.slice(0, -2);
        i++;
      } else {
        const parts = [body];
        i++;
        while (i < lines.length && !lines[i].trim().endsWith('$$')) {
          parts.push(lines[i]);
          i++;
        }
        if (i < lines.length) {
          parts.push(lines[i].trim().slice(0, -2));
          i++;
        }
        body = parts.join(' ');
      }
      out.push(`<div class="m-block">${renderMathHtml(body)}</div>`);
      continue;
    }

    // Headings
    const hm = line.match(/^(#{1,4})\s+(.*)$/);
    if (hm) {
      const lvl = hm[1].length;
      out.push(`<h${lvl}>${renderInline(hm[2])}</h${lvl}>`);
      i++;
      continue;
    }

    // Figure image ![alt](src)
    const im = line.trim().match(/^!\[([^\]]*)\]\(([^)]+)\)$/);
    if (im) {
      const alt = im[1];
      const relSrc = im[2];
      const absSrc = path.resolve(mdDir, relSrc);
      const ext = path.extname(absSrc).toLowerCase();
      let mediaHtml = '';
      if (ext === '.svg' && fs.existsSync(absSrc)) {
        const svgRaw = fs.readFileSync(absSrc, 'utf8');
        mediaHtml = `<div class="fig-svg">${svgRaw}</div>`;
      } else if (fs.existsSync(absSrc)) {
        const b64 = fs.readFileSync(absSrc).toString('base64');
        const mime = ext === '.jpg' || ext === '.jpeg' ? 'image/jpeg' : 'image/png';
        mediaHtml = `<img src="data:${mime};base64,${b64}" alt="${esc(alt)}"/>`;
      }
      out.push(`<figure class="pub-fig">${mediaHtml}<figcaption>${renderInline(alt)}</figcaption></figure>`);
      i++;
      continue;
    }

    // Blockquote
    if (line.trim().startsWith('>')) {
      const qLines = [];
      while (i < lines.length && lines[i].trim().startsWith('>')) {
        qLines.push(lines[i].trim().replace(/^>\s?/, ''));
        i++;
      }
      out.push(`<blockquote>${qLines.map((l) => renderInline(l)).join('<br/>')}</blockquote>`);
      continue;
    }

    // Markdown table
    if (line.trim().startsWith('|') && i + 1 < lines.length && /^\|\s*[-:]+/.test(lines[i + 1].trim())) {
      const parseRow = (r) => r.trim().replace(/^\|/, '').replace(/\|$/, '').split('|').map((c) => c.trim());
      const headers = parseRow(line);
      const aligns = parseRow(lines[i + 1]).map((c) =>
        c.endsWith(':') && c.startsWith(':') ? 'center' : (c.endsWith(':') ? 'right' : 'left')
      );
      i += 2;
      const bodyRows = [];
      while (i < lines.length && lines[i].trim().startsWith('|')) {
        bodyRows.push(parseRow(lines[i]));
        i++;
      }
      const thead = `<thead><tr>${headers.map((h, ci) => `<th style="text-align:${aligns[ci] || 'left'}">${renderInline(h)}</th>`).join('')}</tr></thead>`;
      const tbody = `<tbody>${bodyRows.map((row) => {
        const isNewGroup = row[0] && row[0].startsWith('**');
        return `<tr class="${isNewGroup ? 'grp-start' : ''}">${row.map((cell, ci) => `<td style="text-align:${aligns[ci] || 'left'}">${renderInline(cell)}</td>`).join('')}</tr>`;
      }).join('')}</tbody>`;
      out.push(`<table class="pub-table">${thead}${tbody}</table>`);
      continue;
    }

    // Lists (ordered or unordered, supporting 1 level of nested bullets and start=N)
    if (/^\s*([-*]|\d+\.)\s+/.test(line)) {
      const ordMatch = line.match(/^\s*(\d+)\.\s+/);
      const isOrd = Boolean(ordMatch);
      const startNum = isOrd ? Number(ordMatch[1]) : 1;
      const tag = isOrd ? 'ol' : 'ul';
      const openTag = isOrd && startNum > 1 ? `<ol start="${startNum}">` : `<${tag}>`;
      const items = [];
      while (i < lines.length && /^\s*([-*]|\d+\.)\s+/.test(lines[i])) {
        const cur = lines[i];
        const indent = cur.match(/^(\s*)/)[1].length;
        const txt = cur.replace(/^\s*([-*]|\d+\.)\s+/, '');
        if (indent >= 2 && items.length > 0) {
          items[items.length - 1].sub.push(txt);
        } else {
          items.push({ main: txt, sub: [] });
        }
        i++;
      }
      const liHtml = items.map((it) => {
        const subHtml = it.sub.length ? `<ul>${it.sub.map((s) => `<li>${renderInline(s)}</li>`).join('')}</ul>` : '';
        return `<li>${renderInline(it.main)}${subHtml}</li>`;
      }).join('');
      out.push(`${openTag}${liHtml}</${tag}>`);
      continue;
    }

    // Paragraph
    const pLines = [];
    while (
      i < lines.length &&
      lines[i].trim() &&
      !lines[i].trim().startsWith('#') &&
      !lines[i].trim().startsWith('```') &&
      !lines[i].trim().startsWith('$$') &&
      !lines[i].trim().startsWith('|') &&
      !lines[i].trim().startsWith('>') &&
      !/^!\[/.test(lines[i].trim()) &&
      !/^\s*([-*]|\d+\.)\s+/.test(lines[i])
    ) {
      pLines.push(lines[i].trim());
      i++;
    }
    out.push(`<p>${renderInline(pLines.join(' '))}</p>`);
  }
  return out.join('\n');
}

function buildDocument({ mdPath, title, footerLabel }) {
  const mdAbs = path.resolve(mdPath);
  const mdDir = path.dirname(mdAbs);
  const baseName = path.basename(mdAbs, path.extname(mdAbs));
  const htmlOut = path.join(mdDir, `${baseName}.html`);
  const pdfOut = path.join(mdDir, `${baseName}.pdf`);

  const mdText = fs.readFileSync(mdAbs, 'utf8');
  const firstH1 = (mdText.match(/^#\s+(.+)$/m) || [])[1];
  const docTitle = title || firstH1 || baseName;
  const docFooter = footerLabel || docTitle;
  const bodyHtml = markdownToHtml(mdText, mdDir);

  const fullHtml = `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<title>${esc(docTitle)}</title>
<style>
  @page {
    size: letter;
    margin: 0.65in 0.65in 0.72in 0.65in;
    @bottom-center {
      content: "${docFooter.replace(/"/g, '\\"')}  —  Page " counter(page) " of " counter(pages);
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
      font-size: 8pt;
      color: #64748b;
    }
  }
  a { color: #0284c7; text-decoration: none; }
  a:hover { text-decoration: underline; }
  body {
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, "Helvetica Neue", Arial, sans-serif;
    font-size: 9.8pt;
    line-height: 1.5;
    color: #0f172a;
    max-width: 820px;
    margin: 0 auto;
    padding: 0;
  }
  h1 {
    font-size: 17pt;
    line-height: 1.25;
    color: #0f172a;
    border-bottom: 2.5px solid #0284c7;
    padding-bottom: 8px;
    margin: 0 0 12px;
  }
  h2 {
    font-size: 12.5pt;
    color: #0c4a6e;
    border-bottom: 1px solid #cbd5e1;
    padding-bottom: 3px;
    margin: 18px 0 8px;
    page-break-after: avoid;
  }
  h3 {
    font-size: 10.6pt;
    color: #1e293b;
    margin: 12px 0 5px;
    page-break-after: avoid;
  }
  p { margin: 6px 0 8px; text-align: justify; }
  ul, ol { margin: 5px 0 9px; padding-left: 20px; }
  li { margin: 3px 0; }
  blockquote {
    margin: 8px 0 12px;
    padding: 8px 12px;
    background: #f0f9ff;
    border-left: 3.5px solid #0284c7;
    border-radius: 4px;
    font-size: 9pt;
    color: #1e293b;
  }
  hr { border: none; border-top: 1px solid #e2e8f0; margin: 12px 0; }
  code {
    font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
    font-size: 8.4pt;
    background: #f1f5f9;
    color: #0f172a;
    padding: 1px 4px;
    border-radius: 3px;
  }
  pre.code-block {
    background: #0f172a;
    color: #e2e8f0;
    padding: 10px 12px;
    border-radius: 6px;
    font-size: 7.7pt;
    line-height: 1.38;
    overflow-x: auto;
    white-space: pre-wrap;
    word-break: break-word;
    page-break-inside: avoid;
  }
  pre.code-block code { background: none; color: inherit; padding: 0; font-size: inherit; }

  /* Publication Figures */
  figure.pub-fig {
    margin: 12px 0 14px;
    text-align: center;
    page-break-inside: avoid;
  }
  figure.pub-fig img, figure.pub-fig .fig-svg svg {
    max-width: 100%;
    height: auto;
    border: 1px solid #e2e8f0;
    border-radius: 6px;
  }
  figure.pub-fig figcaption {
    font-size: 8.5pt;
    color: #475569;
    margin-top: 5px;
    font-style: italic;
  }

  /* Publication Tables with Grouped Row Styling */
  table.pub-table {
    width: 100%;
    border-collapse: collapse;
    margin: 10px 0 14px;
    font-size: 8.1pt;
    line-height: 1.35;
  }
  table.pub-table thead { display: table-header-group; }
  table.pub-table tbody tr { break-inside: avoid; page-break-inside: avoid; }
  table.pub-table thead th {
    background: #0f172a;
    color: #f8fafc;
    font-weight: 600;
    padding: 5.5px 6px;
    border: 1px solid #1e293b;
  }
  table.pub-table thead th code {
    background: rgba(255, 255, 255, 0.16);
    color: #f8fafc;
    padding: 1px 4px;
  }
  table.pub-table tbody td {
    padding: 4.5px 6px;
    border-bottom: 1px solid #e2e8f0;
    vertical-align: top;
  }
  table.pub-table tbody tr:nth-child(even) { background: #f8fafc; }
  table.pub-table tbody tr.grp-start td { border-top: 1.5px solid #94a3b8; }

  /* Clean Offline Math Typography */
  .m-block {
    margin: 10px 0;
    padding: 8px 14px;
    background: #f8fafc;
    border: 1px solid #e2e8f0;
    border-radius: 6px;
    text-align: center;
    font-family: Georgia, "Times New Roman", serif;
    font-size: 10.3pt;
    page-break-inside: avoid;
  }
  .m-inline { font-family: Georgia, "Times New Roman", serif; font-size: 10pt; }
  .m-txt { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif; font-size: 8.8pt; font-style: normal; }
  .m-frac { display: inline-flex; flex-direction: column; align-items: center; vertical-align: middle; margin: 0 2px; font-size: 0.92em; }
  .m-num { border-bottom: 1px solid #0f172a; padding: 0 3px 1px; line-height: 1.15; }
  .m-den { padding: 1px 3px 0; line-height: 1.15; }
  .m-rad { border-top: 1px solid #0f172a; padding: 0 2px; }
  .m-sum { font-size: 1.15em; margin: 0 2px; }
  .m-cases { display: inline-flex; align-items: center; vertical-align: middle; }
  .m-brace { font-size: 2.2em; font-weight: 300; line-height: 1; margin-right: 4px; }
  .m-cases table { border-collapse: collapse; text-align: left; font-size: 0.92em; }
  .m-cases td { padding: 1px 6px; }
  .m-case-cond { color: #334155; }
  .ubrace { display: inline-flex; flex-direction: column; align-items: center; vertical-align: top; margin: 0 2px; }
  .ub-expr { border-bottom: 1.3px solid #64748b; padding-bottom: 2px; }
  .ub-lbl { font-family: -apple-system, sans-serif; font-size: 7.5pt; color: #475569; padding-top: 2px; }
</style>
</head>
<body>
${bodyHtml}
</body>
</html>`;

  fs.writeFileSync(htmlOut, fullHtml, 'utf8');
  console.log(`Generated HTML: ${htmlOut}`);

  if (process.argv.includes('--html-only')) {
    return;
  }

  if (!fs.existsSync(CHROME)) {
    console.error(`Chrome not found at ${CHROME}`);
    process.exit(1);
  }

  const profileDir = `/tmp/fia-chrome-pdf-${baseName}`;
  fs.rmSync(profileDir, { recursive: true, force: true });

  execFileSync(CHROME, [
    '--headless=new',
    '--disable-gpu',
    '--no-sandbox',
    `--user-data-dir=${profileDir}`,
    '--no-pdf-header-footer',
    `--print-to-pdf=${pdfOut}`,
    `file://${htmlOut}`
  ], { stdio: 'inherit' });

  fs.rmSync(profileDir, { recursive: true, force: true });
  if (!process.argv.includes('--keep-html')) {
    fs.rmSync(htmlOut, { force: true });
  }

  const kb = (fs.statSync(pdfOut).size / 1024).toFixed(1);
  console.log(`Generated PDF : ${pdfOut} (${kb} KB)`);
}

const inputIdx = process.argv.indexOf('--input');
if (inputIdx !== -1 && process.argv[inputIdx + 1]) {
  buildDocument({ mdPath: process.argv[inputIdx + 1] });
} else {
  for (const doc of DEFAULT_DOCS) {
    if (fs.existsSync(doc.mdPath)) {
      buildDocument(doc);
    }
  }
}
