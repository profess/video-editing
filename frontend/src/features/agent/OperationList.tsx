import type { AgentOperation } from '@/shared/api/types'
import { describeOperation } from '@/shared/lib/describe'
import { cn } from '@/shared/lib/utils'

/** The agent's operations in plain language (struck through once undone). */
export function OperationList({
  operations,
  struck = false,
}: {
  operations: AgentOperation[]
  struck?: boolean
}) {
  if (operations.length === 0) return null
  return (
    <ul className={cn('list-disc space-y-0.5 pl-4 text-xs text-muted-foreground', struck && 'line-through')}>
      {operations.map((operation, index) => (
        <li key={index}>{describeOperation(operation.op, operation.params)}</li>
      ))}
    </ul>
  )
}
