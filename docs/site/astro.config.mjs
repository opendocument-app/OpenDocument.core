import starlight from '@astrojs/starlight';
import { defineConfig } from 'astro/config';
import starlightLinksValidator from 'starlight-links-validator';

const repository = 'https://github.com/opendocument-app/OpenDocument.core';

export default defineConfig({
  site: 'https://docs.opendocument.app',
  integrations: [
    starlight({
      title: 'OpenDocument.core',
      description:
        'Documentation of OpenDocument.core, the C++ library that renders documents to HTML, and of its bindings.',
      logo: { src: './public/favicon.svg' },
      favicon: '/favicon.svg',
      customCss: ['./src/styles/theme.css'],
      expressiveCode: { shiki: { langAlias: { gradle: 'groovy' } } },
      social: [{ icon: 'github', label: 'GitHub', href: repository }],
      // The api references are not pages Astro knows.
      plugins: [starlightLinksValidator({ exclude: ['/cpp/**', '/java/**', '/js/**', '/python/**', '/swift/**'] })],
      sidebar: [
        { label: 'Overview', slug: 'index' },
        {
          label: 'Guides',
          items: [
            'guides/open',
            'guides/render',
            'guides/read',
            'guides/edit',
            'guides/browser-editing',
          ],
        },
        {
          label: 'Concepts',
          items: ['architecture', 'formats'],
        },
        {
          label: 'Languages',
          items: [
            'cpp-setup',
            'bindings/python',
            'bindings/java',
            'bindings/android',
            'bindings/swift',
            'bindings/javascript',
          ],
        },
        {
          label: 'API reference',
          items: [
            { label: 'C++', link: '/cpp/' },
            { label: 'Python', link: '/python/' },
            { label: 'Java and Android', link: '/java/' },
            { label: 'Swift', link: '/swift/documentation/odrcore/' },
            { label: 'JavaScript', link: '/js/' },
          ],
        },
        {
          label: 'Internals',
          collapsed: true,
          items: [{ autogenerate: { directory: 'internals' } }],
        },
        { label: 'Changelog', slug: 'changelog' },
      ],
    }),
  ],
});
