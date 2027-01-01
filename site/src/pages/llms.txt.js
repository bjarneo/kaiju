// The list of the documents for coding agents. See https://llmstxt.org
import { DOCUMENTS } from '../documents.js'

export function GET({ site }) {
  const link = (title, file, about) => `- [${title}](${new URL(`${import.meta.env.BASE_URL}${file}.md`, site)}): ${about}`
  return new Response(`# Kaiju

> Kaiju is a terminal for Linux with Wayland. It has shaders, split panes with layouts, plugins, and the colors of the Omarchy theme. Scripts and coding agents control each window with \`kaiju ctl\`.

These documents describe the newest code. For the installed version, run \`kaiju --help\`, \`kaiju ctl --help\` and \`kaiju --skill\`.

## Coding agents

${link('Agent skill', 'skills/kaiju/SKILL', 'How to control a window: run commands in a side pane, wait for them, read their output, and change the look')}
${link('AGENTS.md', 'AGENTS', 'How to change the code of Kaiju')}

## Documentation

${DOCUMENTS.slice(1).map(({ name, title, about }) => link(title, `docs/${name}`, about)).join('\n')}
`)
}
