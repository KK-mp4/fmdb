import { SchematicRenderer } from 'schematic-renderer';
import { Box3, Mesh, MeshStandardMaterial, NoToneMapping, OrthographicCamera, SRGBColorSpace, Vector3 } from 'three';
import packUrl from '../.cache/assets/fmdb-1.20.4.zip?url';
import assetLock from '../assets.lock.json';

export function createViewerLayout(instance: SchematicRenderer) {
  const camera = instance.cameraManager.activeCamera.camera;
  if (!(camera instanceof OrthographicCamera)) throw new Error('Preview requires an orthographic camera');
  const bounds = new Box3();
  for (const schematic of instance.schematicManager!.getAllSchematics()) bounds.expandByObject(schematic.group);
  // The library's block bounds are half a block away from the drawn meshes.
  // Center the orbit on the geometry while preserving the initial viewing angle.
  const controls = instance.cameraManager.controls.get(instance.cameraManager.activeControlKey);
  const center = bounds.getCenter(new Vector3());
  camera.position.add(center.clone().sub(controls.target)); controls.target.copy(center); controls.update();
  camera.updateMatrixWorld(true);
  const size = bounds.applyMatrix4(camera.matrixWorldInverse).getSize(new Vector3());
  return (width: number, height: number, left: number, top: number, focusWidth: number, focusHeight: number) => {
    instance.renderManager?.resize(width, height);
    const aspect = focusWidth / focusHeight;
    const viewHeight = Math.max(size.y * 1.3, size.x * 1.3 / aspect, 5);
    camera.left = -viewHeight * aspect / 2; camera.right = viewHeight * aspect / 2;
    camera.top = viewHeight / 2; camera.bottom = -viewHeight / 2;
    // Expand the view around the space beside the panels. Moving the projection
    // keeps the orbit target on the machine, including while zooming or rotating.
    camera.setViewOffset(focusWidth, focusHeight, -left, -top, width, height);
    instance.invalidate();
  };
}

export async function createViewer(canvas: HTMLCanvasElement, bytes: ArrayBuffer, interactive: boolean): Promise<SchematicRenderer> {
  const backgroundColor = getComputedStyle(document.documentElement).getPropertyValue('--background').trim();
  let initialized!: (renderer: SchematicRenderer) => void;
  const ready = new Promise<SchematicRenderer>(accept => { initialized = accept; });
  let rendered!: () => void;
  const meshesReady = new Promise<void>(accept => { rendered = accept; });
  const instance = new SchematicRenderer(canvas, {}, {
    [`fmdb-${assetLock.renderer_pack_sha256}`]: async () => {
      const response = await fetch(packUrl);
      if (!response.ok) throw new Error('Programmer Art resource pack is unavailable');
      return response.blob();
    },
  }, {
    backgroundColor,
    showGrid: false, showAxes: false, enableGizmos: false,
    enableInteraction: interactive, enableDragAndDrop: false, enableProgressBar: false,
    enableAutoOrbit: false, enableAnimatedTextures: false,
    maxPixelRatio: 1, meshBuildingMode: 'immediate',
    webgpuOptions: { preferWebGPU: false },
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
    // Minecraft PNGs contain sRGB colors. The library marks its atlas as
    // untagged data, causing Three.js to brighten it again on output.
    instance.sceneManager.scene.traverse(object => {
      if (!(object instanceof Mesh)) return;
      for (const material of Array.isArray(object.material) ? object.material : [object.material]) {
        if (!(material instanceof MeshStandardMaterial)) continue;
        for (const texture of [material.map, material.emissiveMap]) {
          if (texture && texture.colorSpace !== SRGBColorSpace) { texture.colorSpace = SRGBColorSpace; texture.needsUpdate = true; }
        }
        material.needsUpdate = true;
      }
    });
    instance.sceneManager.updateLight('ambientLight', { intensity: 2.0 });
    instance.sceneManager.updateLight('directionalLight', { intensity: 1.0 });
    if (!instance.renderManager) throw new Error('Renderer did not initialize its render manager');
    instance.renderManager.renderer.outputColorSpace = SRGBColorSpace;
    instance.renderManager.renderer.toneMapping = NoToneMapping;
    instance.renderManager?.resize(canvas.clientWidth, canvas.clientHeight);
    instance.cameraManager.switchCameraPreset('isometric');
    instance.cameraManager.setIsometricAngles(35.26438968, 45, false);
    await instance.cameraManager.focusOnSchematics({ animationDuration: 0, padding: 0.08, useTightBounds: true });
    if (interactive) {
      const controls = instance.cameraManager.controls.get(instance.cameraManager.activeControlKey);
      controls.minPolarAngle = 0; controls.maxPolarAngle = Math.PI;
      controls.enablePan = false;
      controls.update();
    }
    instance.setBackgroundColor(backgroundColor);
    instance.invalidate();
    await new Promise<void>(accept => requestAnimationFrame(() => requestAnimationFrame(() => accept())));
    instance.renderManager?.render();
    return instance;
  } catch (error) {
    clearTimeout(timeout); instance.dispose(); throw error;
  }
}
