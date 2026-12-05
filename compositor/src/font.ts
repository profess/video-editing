/** Register the exact same font in the editor and the renderer. */
export async function loadFont(url: string): Promise<void> {
  const font = await new FontFace('DejaVu Sans', `url(${url})`).load()
  document.fonts.add(font)
  await document.fonts.ready
}
