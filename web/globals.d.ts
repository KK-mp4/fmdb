/// <reference types="vite/client" />
export {};
declare global {
  interface Window {
    fmdbState?: { ready: boolean; visibleIds: number[]; filterError: string; route: string; viewerStatus: string };
    fmdbFilterIds?: (filter: string) => number[];
    fmdbRender?: () => Promise<string>;
  }
}
