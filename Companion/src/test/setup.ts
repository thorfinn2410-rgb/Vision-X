import { cleanup } from '@testing-library/react';
import { afterEach } from 'vitest';

afterEach(() => cleanup());

// jsdom has no layout: scrolling (App's section switch) does nothing.
if (typeof window !== 'undefined') window.scrollTo = () => {};
