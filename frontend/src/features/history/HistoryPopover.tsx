import { BotIcon, HistoryIcon, UserIcon } from 'lucide-react'

import { describeOperation } from '@/shared/lib/describe'
import { cn } from '@/shared/lib/utils'
import { Button } from '@/shared/ui/button'
import { Popover, PopoverContent, PopoverTrigger } from '@/shared/ui/popover'
import { ScrollArea } from '@/shared/ui/scroll-area'

import { useHistory } from './useHistory'

export function HistoryPopover({ projectId }: { projectId: string }) {
  const history = useHistory(projectId).data ?? []
  return (
    <Popover>
      <PopoverTrigger asChild>
        <Button variant="ghost" size="icon-sm" aria-label="Edit history">
          <HistoryIcon />
        </Button>
      </PopoverTrigger>
      <PopoverContent align="end" className="w-80 p-0">
        <div className="border-b px-3 py-2 text-sm font-medium">History</div>
        <ScrollArea className="max-h-80">
          {history.length === 0 ? (
            <p className="p-3 text-xs text-muted-foreground">No edits yet.</p>
          ) : (
            <ol className="flex flex-col-reverse">
              {history.map((entry) => (
                <li
                  key={entry.seq}
                  className={cn(
                    'flex gap-2 border-b px-3 py-2 text-xs last:border-0',
                    !entry.applied && 'opacity-45',
                  )}
                >
                  {entry.actor === 'agent' ? (
                    <BotIcon className="mt-0.5 size-3.5 shrink-0 text-violet-400" aria-label="Agent" />
                  ) : (
                    <UserIcon className="mt-0.5 size-3.5 shrink-0 text-muted-foreground" aria-label="You" />
                  )}
                  <div className="min-w-0">
                    {entry.operations.map((operation, index) => (
                      <p key={index} className="truncate">
                        {describeOperation(
                          String(operation.op),
                          (operation.params ?? {}) as Record<string, unknown>,
                        )}
                      </p>
                    ))}
                    <p className="text-muted-foreground">
                      {new Date(entry.created_at + 'Z').toLocaleTimeString()}
                      {!entry.applied && ' · undone'}
                    </p>
                  </div>
                </li>
              ))}
            </ol>
          )}
        </ScrollArea>
      </PopoverContent>
    </Popover>
  )
}
