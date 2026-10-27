import { render, screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { useState } from 'react'
import { describe, expect, it, vi } from 'vitest'
import { PromptEditor } from './PromptEditor'

function Harness({ initial = '', onSubmit = vi.fn(), maxChars = 400 }: { initial?: string; onSubmit?: () => void; maxChars?: number }) {
  const [value, setValue] = useState(initial)
  return <PromptEditor value={value} onChange={setValue} onSubmit={onSubmit} submitting={false} maxChars={maxChars} />
}

describe('PromptEditor', () => {
  it('disables submit when the prompt is empty or whitespace', async () => {
    render(<Harness initial="   " />)
    expect(screen.getByRole('button', { name: /submit/i })).toBeDisabled()
  })

  it('shows the character count and enables submit for a valid prompt', async () => {
    render(<Harness />)
    await userEvent.type(screen.getByLabelText(/your prompt/i), 'Extract it')
    expect(screen.getByText('10 / 400 characters')).toBeInTheDocument()
    expect(screen.getByRole('button', { name: /submit/i })).toBeEnabled()
  })

  it("blocks prompts over the task's budget", () => {
    render(<Harness initial={'x'.repeat(401)} />)
    expect(screen.getByRole('button', { name: /submit/i })).toBeDisabled()
    expect(screen.getByLabelText(/your prompt/i)).toHaveAttribute('aria-invalid', 'true')
  })

  it('submits with Cmd/Ctrl+Enter', async () => {
    const onSubmit = vi.fn()
    render(<Harness initial="go" onSubmit={onSubmit} />)
    screen.getByLabelText(/your prompt/i).focus()
    await userEvent.keyboard('{Control>}{Enter}{/Control}')
    expect(onSubmit).toHaveBeenCalledOnce()
  })
})
