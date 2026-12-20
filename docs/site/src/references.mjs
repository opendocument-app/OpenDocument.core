// The API references, each written by the generator of its language. They are
// not pages Astro knows, so the build puts the header of the site on them.

import { globSync, readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

export const references = [
  { label: 'C++', link: '/cpp/' },
  { label: 'Python', link: '/python/' },
  { label: 'Java and Android', link: '/java/' },
  { label: 'Swift', link: '/swift/documentation/odrcore/' },
  { label: 'JavaScript', link: '/js/' },
];

const directory = ({ link }) => link.split('/')[1];

// In a shadow root, so the styles of the generators do not reach it.
function header(current) {
  const links = references.map(
    (reference) =>
      `<a href="${reference.link}"${reference === current ? ' aria-current="true"' : ''}>${reference.label}</a>`,
  );
  return `<odr-header><template shadowrootmode="open">
<link rel="stylesheet" href="/reference-header.css">
<a class="home" href="/" aria-label="OpenDocument.core"><img src="/favicon.svg" alt="" width="24" height="24"><span>OpenDocument.core</span></a>
<nav aria-label="Documentation"><a href="/guides/open/">Guides</a><span class="group">API</span>${links.join('')}</nav>
<a class="website" href="https://opendocument.app/">opendocument.app</a>
</template></odr-header>`;
}

function addHeader(html, current) {
  const end = html.indexOf('</head>');
  const head = html.slice(0, end);
  const body = html.slice(end);
  // doxygen measures this element to lay out the rest
  const start = /<body[^>]*>(\s*<div id="top">)?/;
  if (end < 0 || !start.test(body)) throw new Error('not a page');
  return (
    head.replace('<html', `<html data-reference="${directory(current)}"`) +
    '<link rel="stylesheet" href="/reference.css">' +
    body.replace(start, (tag) => tag + header(current))
  );
}

export function referenceHeader() {
  return {
    name: 'reference-header',
    hooks: {
      'astro:build:done': ({ dir, logger }) => {
        for (const reference of references) {
          const root = path.join(fileURLToPath(dir), directory(reference));
          let pages = 0;
          for (const file of globSync(path.join(root, '**/*.html'))) {
            const html = readFileSync(file, 'utf8');
            if (/http-equiv="refresh"/i.test(html)) continue;
            try {
              writeFileSync(file, addHeader(html, reference));
            } catch (error) {
              throw new Error(`${file}: ${error.message}`);
            }
            pages += 1;
          }
          logger.info(`${reference.label}: ${pages} pages`);
        }
      },
    },
  };
}
