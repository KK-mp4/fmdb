import { SchematicRenderer } from 'schematic-renderer';

export async function createViewer(canvas: HTMLCanvasElement, bytes: ArrayBuffer, interactive: boolean): Promise<SchematicRenderer> {
  let initialized!: (renderer: SchematicRenderer) => void;
  const ready = new Promise<SchematicRenderer>(accept => { initialized = accept; });
  let rendered!: () => void;
  const meshesReady = new Promise<void>(accept => { rendered = accept; });
  const instance = new SchematicRenderer(canvas, {}, {
    vanilla: async () => {
      const response = await fetch('/assets/vanilla-1.20.4.zip');
      if (!response.ok) throw new Error('Vanilla resource pack is unavailable');
      return response.blob();
    },
  }, {
    backgroundColor: '#111820',
    showGrid: false, showAxes: false, enableGizmos: false,
    enableInteraction: interactive, enableDragAndDrop: false, enableProgressBar: false,
    enableAutoOrbit: false, enableAnimatedTextures: false,
    maxPixelRatio: 1, meshBuildingMode: 'immediate',
    cameraOptions: { defaultCameraPreset: 'isometric', enableZoomInOnLoad: false, autoOrbitAfterZoom: false },
    keyboardControlsOptions: { enabled: false },
    simulationOptions: { enableSimulation: false, autoInitialize: false },
    sidebarOptions: { enabled: false },
    postProcessingOptions: { enabled: false },
    wasmMeshBuilderOptions: { maxWorkers: 1 },
    resourcePackOptions: { showMissingPackNotice: false },
    callbacks: { onRendererInitialized: initialized, onSchematicRendered: () => rendered() },
  });
  let timeout: ReturnType<typeof setTimeout> | undefined;
  try {
    const deadline = new Promise<never>((_, reject) => { timeout = setTimeout(() => reject(new Error('Renderer initialization or mesh generation timed out')), 90000); });
    await Promise.race([ready, deadline]);
    if (!instance.schematicManager) throw new Error('Renderer did not initialize its schematic manager');
    await instance.schematicManager.loadSchematic('machine', bytes);
    await Promise.race([meshesReady, deadline]);
    clearTimeout(timeout);
    instance.renderManager?.resize(canvas.clientWidth, canvas.clientHeight);
    instance.cameraManager.switchCameraPreset('isometric');
    instance.cameraManager.setIsometricAngles(35.26438968, 45, false);
    await instance.cameraManager.focusOnSchematics({ animationDuration: 0, padding: 0.08, useTightBounds: true });
    instance.sceneManager.setBackgroundColor('#111820');
    instance.invalidate();
    await new Promise<void>(accept => requestAnimationFrame(() => requestAnimationFrame(() => accept())));
    instance.renderManager?.render();
    return instance;
  } catch (error) {
    clearTimeout(timeout); instance.dispose(); throw error;
  }
}
