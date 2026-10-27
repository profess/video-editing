import type { ReactNode } from 'react'
import { Navigate, Route, Routes } from 'react-router-dom'
import { Layout } from '@/components/Layout'
import { useAuth } from '@/lib/auth'
import { AdminPage } from '@/pages/Admin'
import { LoginPage } from '@/pages/Login'
import { PlayPage } from '@/pages/Play'
import { ResultsPage } from '@/pages/Results'
import { TasksPage } from '@/pages/Tasks'

function RequireAuth({ children }: { children: ReactNode }) {
  const { token } = useAuth()
  return token ? children : <Navigate to="/login" replace />
}

export default function App() {
  return (
    <Routes>
      <Route path="/login" element={<LoginPage />} />
      <Route
        element={
          <RequireAuth>
            <Layout />
          </RequireAuth>
        }
      >
        <Route path="/" element={<TasksPage />} />
        <Route path="/play/:matchId" element={<PlayPage />} />
        <Route path="/matches/:matchId" element={<ResultsPage />} />
        <Route path="/admin" element={<AdminPage />} />
      </Route>
      <Route path="*" element={<Navigate to="/" replace />} />
    </Routes>
  )
}
