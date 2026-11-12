import { zodResolver } from '@hookform/resolvers/zod'
import { PlusIcon } from 'lucide-react'
import { useState } from 'react'
import { Controller, useForm } from 'react-hook-form'
import { useNavigate } from 'react-router'
import { toast } from 'sonner'
import { z } from 'zod'

import { Button } from '@/shared/ui/button'
import {
  Dialog,
  DialogContent,
  DialogDescription,
  DialogFooter,
  DialogHeader,
  DialogTitle,
  DialogTrigger,
} from '@/shared/ui/dialog'
import { Field, FieldError, FieldGroup, FieldLabel } from '@/shared/ui/field'
import { Input } from '@/shared/ui/input'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/shared/ui/select'

import { useCreateProject } from './api'

const RESOLUTIONS = {
  '1080p': { label: '1080p landscape (1920×1080)', width: 1920, height: 1080 },
  '720p': { label: '720p landscape (1280×720)', width: 1280, height: 720 },
  vertical: { label: 'Vertical (1080×1920)', width: 1080, height: 1920 },
} as const

const FRAME_RATES = ['24', '30', '60', '120'] as const

const schema = z.object({
  name: z.string().trim().min(1, 'Give the project a name').max(200),
  resolution: z.enum(['1080p', '720p', 'vertical']),
  fps: z.enum(FRAME_RATES),
})
type FormValues = z.infer<typeof schema>

export function CreateProjectDialog() {
  const [open, setOpen] = useState(false)
  const navigate = useNavigate()
  const createProject = useCreateProject()
  const form = useForm<FormValues>({
    resolver: zodResolver(schema),
    defaultValues: { name: '', resolution: '1080p', fps: '60' },
  })

  const onSubmit = form.handleSubmit(async (values) => {
    const { width, height } = RESOLUTIONS[values.resolution]
    try {
      const project = await createProject.mutateAsync({
        name: values.name,
        width,
        height,
        fps: Number(values.fps),
      })
      setOpen(false)
      form.reset()
      void navigate(`/projects/${project.id}`)
    } catch (error) {
      toast.error(error instanceof Error ? error.message : 'Could not create the project')
    }
  })

  return (
    <Dialog open={open} onOpenChange={setOpen}>
      <DialogTrigger asChild>
        <Button>
          <PlusIcon /> New project
        </Button>
      </DialogTrigger>
      <DialogContent>
        <form onSubmit={onSubmit} className="flex flex-col gap-6">
          <DialogHeader>
            <DialogTitle>New project</DialogTitle>
            <DialogDescription>Resolution and frame rate are fixed once created.</DialogDescription>
          </DialogHeader>
          <FieldGroup>
            <Field data-invalid={!!form.formState.errors.name}>
              <FieldLabel htmlFor="project-name">Name</FieldLabel>
              <Input id="project-name" autoFocus placeholder="My edit" {...form.register('name')} />
              <FieldError>{form.formState.errors.name?.message}</FieldError>
            </Field>
            <Field>
              <FieldLabel>Resolution</FieldLabel>
              <Controller
                control={form.control}
                name="resolution"
                render={({ field }) => (
                  <Select value={field.value} onValueChange={field.onChange}>
                    <SelectTrigger aria-label="Resolution">
                      <SelectValue />
                    </SelectTrigger>
                    <SelectContent>
                      {Object.entries(RESOLUTIONS).map(([key, preset]) => (
                        <SelectItem key={key} value={key}>
                          {preset.label}
                        </SelectItem>
                      ))}
                    </SelectContent>
                  </Select>
                )}
              />
            </Field>
            <Field>
              <FieldLabel>Frame rate</FieldLabel>
              <Controller
                control={form.control}
                name="fps"
                render={({ field }) => (
                  <Select value={field.value} onValueChange={field.onChange}>
                    <SelectTrigger aria-label="Frame rate">
                      <SelectValue />
                    </SelectTrigger>
                    <SelectContent>
                      {FRAME_RATES.map((fps) => (
                        <SelectItem key={fps} value={fps}>
                          {fps} fps
                        </SelectItem>
                      ))}
                    </SelectContent>
                  </Select>
                )}
              />
            </Field>
          </FieldGroup>
          <DialogFooter>
            <Button type="submit" disabled={createProject.isPending}>
              Create
            </Button>
          </DialogFooter>
        </form>
      </DialogContent>
    </Dialog>
  )
}
