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
      social: [{ icon: 'github', label: 'GitHub', href: repository }],
      // The api reference is not a page Astro knows.
      plugins: [starlightLinksValidator({ exclude: ['/cpp/**'] })],
      sidebar: [
        { label: 'Overview', slug: 'index' },
        {
          label: 'Concepts',
          items: ['architecture', 'formats'],
        },
        {
          label: 'Bindings',
          items: [
            'bindings/python',
            'bindings/java',
            'bindings/android',
            'bindings/swift',
            'bindings/javascript',
          ],
        },
        {
          label: 'API reference',
          items: [{ label: 'C++', link: '/cpp/' }],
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
