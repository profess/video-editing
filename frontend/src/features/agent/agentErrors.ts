/** Plain-language explanations of agent job failure codes (backend plan §7.2). */
export function agentErrorMessage(code: string | undefined): string {
  switch (code) {
    case 'version_conflict':
      return 'The project was edited while the agent was working, so nothing was saved. Try again.'
    case 'timeout':
      return 'The agent took too long and stopped. Nothing was changed. Try a simpler request.'
    case 'step_limit':
      return 'The agent could not finish within its step limit. Nothing was changed.'
    case 'llm_error':
      return 'The language model could not be reached. Nothing was changed.'
    case 'interrupted':
      return 'The server restarted while the agent was working. Nothing was changed.'
    default:
      return 'The agent failed. Nothing was changed.'
  }
}
