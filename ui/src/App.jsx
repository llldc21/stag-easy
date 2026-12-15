import { useEffect, useState } from 'react'
import Hub from './Hub.jsx'
import Rack from './prototypes/Rack.jsx'
import Console from './prototypes/Console.jsx'
import Focus from './prototypes/Focus.jsx'

const ROUTES = {
  '': Rack,
  '#/hub': Hub,
  '#/rack': Rack,
  '#/console': Console,
  '#/focus': Focus,
}

function useHashRoute() {
  const [hash, setHash] = useState(() => window.location.hash)
  useEffect(() => {
    const onChange = () => setHash(window.location.hash)
    window.addEventListener('hashchange', onChange)
    return () => window.removeEventListener('hashchange', onChange)
  }, [])
  return hash
}

export default function App() {
  const hash = useHashRoute()
  const Page = ROUTES[hash] ?? Rack
  return <Page />
}
