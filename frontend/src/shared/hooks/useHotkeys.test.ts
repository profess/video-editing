import { isTyping } from './useHotkeys'

function element(html: string, selector: string): HTMLElement {
  document.body.innerHTML = html
  return document.querySelector<HTMLElement>(selector)!
}

it.each([
  ['an input', '<input id="x" />', false],
  ['a contenteditable', '<div id="x" contenteditable="true"></div>', false],
  ['inside a dialog', '<div role="dialog"><button id="x"></button></div>', false],
  [
    'a focused slider (it handles its own arrow keys)',
    '<div id="x" role="slider" tabindex="0"></div>',
    false,
  ],
  ['inside a slider', '<div role="slider"><span id="x"></span></div>', false],
  ['a plain button', '<button id="x"></button>', true],
])('global shortcuts on %s: %s', (_, html, fires) => {
  const target = element(html, '#x')
  if (html.includes('contenteditable')) Object.defineProperty(target, 'isContentEditable', { value: true })
  expect(!isTyping(target)).toBe(fires)
})
