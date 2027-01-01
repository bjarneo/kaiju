// The documents as Markdown, for coding agents. Each file has the same place as in the repository, so the links between the files work.
import agents from '../../../AGENTS.md?raw'
import skill from '../../../skills/kaiju/SKILL.md?raw'
import { DOCUMENTS } from '../documents.js'

const files = new Map([['AGENTS', agents], ['skills/kaiju/SKILL', skill], ...DOCUMENTS.map(({ name, text }) => [`docs/${name}`, text])])

export const getStaticPaths = () => [...files.keys()].map((file) => ({ params: { file } }))
export const GET = ({ params }) => new Response(files.get(params.file).replaceAll('](../assets/', '](https://github.com/bjarneo/kaiju/raw/main/assets/'))
