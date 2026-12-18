import React from 'react';
import ReactDOM from 'react-dom/client';
import { injectThemeVars } from '@dia/editor-ui';
import AIInspector from './AIInspector';

injectThemeVars();

ReactDOM.createRoot(document.getElementById('root')!).render(
  <React.StrictMode>
    <AIInspector />
  </React.StrictMode>
);
