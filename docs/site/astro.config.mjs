import { unified } from "@astrojs/markdown-remark";
import starlight from "@astrojs/starlight";
import { defineConfig } from "astro/config";
import starlightLinksValidator from "starlight-links-validator";

import { languages, linkNames, referenceSidebar } from "./src/references.mjs";

const repository = "https://github.com/opendocument-app/OpenDocument.core";

export default defineConfig({
  site: "https://docs.opendocument.app",
  markdown: { processor: unified({ remarkPlugins: [linkNames] }) },
  integrations: [
    starlight({
      title: "OpenDocument.core",
      description:
        "Documentation of OpenDocument.core, the C++ library that renders documents to HTML, and of its bindings.",
      logo: { src: "./public/favicon.svg" },
      favicon: "/favicon.svg",
      customCss: ["./src/styles/theme.css"],
      expressiveCode: {
        themes: ["github-dark-default", "github-light-default"],
        styleOverrides: {
          borderRadius: "0.625rem",
          borderColor: "var(--odr-line)",
          codeBackground: "var(--odr-card)",
          frames: { frameBoxShadowCssValue: "none" },
        },
        shiki: { langAlias: { gradle: "groovy" } },
      },
      social: [
        {
          icon: "external",
          label: "opendocument.app",
          href: "https://opendocument.app/",
        },
        { icon: "github", label: "GitHub", href: repository },
      ],
      head: [
        {
          // the references are long: show where the page is in the menu
          tag: "script",
          content: `addEventListener('DOMContentLoaded', () => {
            const pane = document.getElementById('starlight__sidebar');
            const link = pane?.querySelector('[aria-current="page"]');
            if (!link) return;
            const { top, bottom } = link.getBoundingClientRect();
            if (top < pane.getBoundingClientRect().top || bottom > innerHeight) {
              pane.scrollTop += top - innerHeight / 2;
            }
          });`,
        },
      ],
      plugins: [starlightLinksValidator()],
      routeMiddleware: "./src/sidebar.ts",
      sidebar: [
        { label: "Overview", slug: "index" },
        {
          label: "Guides",
          items: [
            "guides/install",
            "guides/open",
            "guides/render",
            "guides/read",
            "guides/edit",
            "guides/browser-editing",
          ],
        },
        {
          label: "Concepts",
          items: ["architecture", "formats"],
        },
        {
          label: "Languages",
          items: [
            "cpp-setup",
            "bindings/python",
            "bindings/java",
            "bindings/android",
            "bindings/swift",
            "bindings/javascript",
          ],
        },
        {
          label: "API reference",
          items: languages.map(({ id, label }) => ({ label, link: `/${id}/` })),
        },
        {
          label: "Internals",
          collapsed: true,
          items: [{ autogenerate: { directory: "internals" } }],
        },
        { label: "Changelog", slug: "changelog" },
        ...referenceSidebar(),
      ],
    }),
  ],
});
