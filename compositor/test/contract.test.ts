/** Contract with the Python registries (G10): capabilities.json (generated from GET
 * /capabilities) lists exactly what the compositor implements, both ways. */
import capabilities from '../src/capabilities.json'
import * as registry from '../src/registry'

it.each([
  ['track_kinds', registry.trackKinds],
  ['overlay_item_kinds', registry.overlayItemKinds],
  ['properties', registry.properties],
  ['effects', registry.effects],
  ['transitions', registry.transitions],
] as const)('%s match', (name, implemented) => {
  expect(Object.keys(implemented).sort()).toEqual([...capabilities[name]].sort())
})
