import { useQuery } from '@tanstack/react-query'
import { Link, Outlet } from 'react-router-dom'
import { api } from '@/api/client'
import { Button } from '@/components/ui/button'
import { useAuth } from '@/lib/auth'

export function Layout() {
  const { signOut } = useAuth()
  const me = useQuery({ queryKey: ['me'], queryFn: api.me })

  return (
    <div className="min-h-svh bg-background text-foreground">
      <header className="border-b">
        <div className="mx-auto flex max-w-5xl items-center justify-between gap-4 px-4 py-3">
          <Link to="/" className="font-heading text-lg font-semibold tracking-tight">
            Prompt Arena
          </Link>
          <div className="flex items-center gap-3 text-sm">
            <Link to="/leaderboard" className="text-muted-foreground hover:text-foreground">
              Leaderboard
            </Link>
            <Link to="/history" className="text-muted-foreground hover:text-foreground">
              History
            </Link>
            {me.data?.is_admin && (
              <Link to="/admin" className="text-muted-foreground hover:text-foreground">
                Admin
              </Link>
            )}
            {me.data && (
              <Link to={`/u/${me.data.username}`} className="text-muted-foreground hover:text-foreground">
                {me.data.username} · <span className="tabular-nums">{me.data.rating}</span>
              </Link>
            )}
            <Button variant="ghost" size="sm" onClick={signOut}>
              Sign out
            </Button>
          </div>
        </div>
      </header>
      <main className="mx-auto max-w-5xl px-4 py-8">
        <Outlet />
      </main>
    </div>
  )
}
