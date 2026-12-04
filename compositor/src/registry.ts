/** What the compositor implements, checked against capabilities.json (contract test, G10).
 * Adding a property/effect/transition in Python fails that test until it is added here. */
export const trackKinds = { video: 'layer', audio: 'mix', overlay: 'items' } as const
export const overlayItemKinds = { text: 'drawText' } as const
export const properties = {} as const
export const effects = {} as const
export const transitions = {} as const
