import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

// Colors live in the token definitions of index.css. Components must use the
// generated utility classes or var(--color-*).
const src = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'src')
const hex = /#[0-9a-fA-F]{3,8}/
const palette =
  /\b(?:bg|text|border|from|to|via|ring|shadow|fill|stroke)-(?:emerald|red|green|blue|amber|yellow|purple|pink|cyan|violet|orange|teal|lime|rose|sky|indigo|fuchsia|slate|gray|zinc|neutral|stone)-\d+/

const problems = []
const walk = (dir) => {
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const file = path.join(dir, entry.name)
    if (entry.isDirectory()) {
      walk(file)
      continue
    }
    if (!/\.(jsx?|css)$/.test(entry.name) || entry.name === 'index.css') continue
    fs.readFileSync(file, 'utf8')
      .split('\n')
      .forEach((line, index) => {
        const match = line.match(hex) ?? line.match(palette)
        if (match) {
          problems.push(`${path.relative(src, file)}:${index + 1}: ${match[0]}`)
        }
      })
  }
}
walk(src)

if (problems.length > 0) {
  console.error('Cores fora dos tokens (use index.css ou var(--color-*)):')
  for (const problem of problems) console.error(`  ${problem}`)
  process.exit(1)
}
console.log('tokens: nenhuma cor fora de index.css')
