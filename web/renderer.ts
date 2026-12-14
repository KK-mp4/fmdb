import { SchematicRenderer } from 'schematic-renderer';
import { Box3, Group, MathUtils, Mesh, MeshStandardMaterial, NoToneMapping, Object3D, OrthographicCamera, SRGBColorSpace, Vector3 } from 'three';
import packUrl from '../.cache/assets/fmdb-1.20.4.zip?url';
import assetLock from '../assets.lock.json';

interface MobileEntity {
  id: string;
  position: [number, number, number];
  nbt: string;
}

interface EntityNbt {
  Rotation?: { List: Record<string, number>[] };
  BlockState?: { Compound: {
    id?: { String: string }; Name?: { String: string };
    properties?: { Compound: Record<string, { String: string }> };
    Properties?: { Compound: Record<string, { String: string }> };
  } };
}

function disposeEntityMeshes(root: Object3D) {
  root.traverse(object => {
    if (!(object instanceof Mesh)) return;
    object.geometry.dispose();
    for (const material of Array.isArray(object.material) ? object.material : [object.material]) {
      if (material instanceof MeshStandardMaterial) {
        material.map?.dispose(); material.emissiveMap?.dispose();
      }
      material.dispose();
    }
  });
}

async function addEntities(instance: SchematicRenderer, groups: Group[]) {
  for (const schematic of instance.schematicManager!.getAllSchematics()) {
    const group = new Group(); group.name = 'mobile-entities';
    groups.push(group); schematic.group.add(group);
    for (const entity of schematic.schematicWrapper.get_entities() as MobileEntity[]) {
      const kind = entity.id.replace(/^minecraft:/, '');
      // Nucleation exposes NBT as JSON with typed tags, including Float/List/Compound.
      const nbt = JSON.parse(entity.nbt) as EntityNbt;
      let mesh;
      if (['minecart', 'chest_minecart', 'hopper_minecart', 'furnace_minecart'].includes(kind)) {
        mesh = await instance.cubane.getEntityMesh(kind);
        const rotation = nbt.Rotation?.List.map(tag => Object.values(tag)[0]) ?? [0, 0];
        // Minecraft minecart yaw starts along X; the bundled model runs along Z.
        mesh.rotation.set(MathUtils.degToRad(rotation[1]), Math.PI / 2 - MathUtils.degToRad(rotation[0]), 0, 'YXZ');
      } else if (kind === 'tnt') {
        mesh = await instance.cubane.getBlockMesh('minecraft:tnt');
      } else if (kind === 'falling_block') {
        const state = nbt.BlockState?.Compound;
        const name = (state?.id ?? state?.Name)?.String;
        if (!name) throw new Error('Falling block entity has no block state');
        const properties = Object.entries((state?.properties ?? state?.Properties)?.Compound ?? {})
          .map(([key, value]) => `${key}=${value.String}`).join(',');
        mesh = await instance.cubane.getBlockMesh(properties ? `${name}[${properties}]` : name);
      } else {
        throw new Error(`Unsupported preview entity: ${entity.id}`);
      }
      // A model can finish loading after the viewer's initialization timed out.
      if (!group.parent) { disposeEntityMeshes(mesh); return; }
      mesh.name = `entity_${kind}`; mesh.userData.entityId = entity.id;
      // Blocks are centered on integer coordinates. Cubane already lowers its
      // entity models by half a block on Y, so only X/Z need the corner offset.
      mesh.position.set(entity.position[0] - 0.5, entity.position[1], entity.position[2] - 0.5);
      group.add(mesh);
    }
  }
}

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

export async function createViewer(canvas: HTMLCanvasElement, bytes: ArrayBuffer, interactive: boolean, blockCount: number): Promise<SchematicRenderer> {
  const large = blockCount >= 16_384;
  const backgroundColor = interactive
    ? getComputedStyle(document.documentElement).getPropertyValue('--background').trim()
    : 0;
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
    maxPixelRatio: 1, meshBuildingMode: large ? 'batched' : 'immediate',
    webgpuOptions: { preferWebGPU: false },
    cameraOptions: { defaultCameraPreset: 'isometric', enableZoomInOnLoad: false, autoOrbitAfterZoom: false },
    keyboardControlsOptions: { enabled: false },
    simulationOptions: { enableSimulation: false, autoInitialize: false },
    sidebarOptions: { enabled: false },
    postProcessingOptions: { enabled: false },
    // The batched builder keeps one worker for the whole build.
    wasmMeshBuilderOptions: { maxWorkers: 1 },
    resourcePackOptions: { showMissingPackNotice: false },
    callbacks: { onRendererInitialized: initialized, onSchematicRendered: () => rendered() },
  });
  const entities: Group[] = [];
  const dispose = instance.dispose.bind(instance);
  instance.dispose = () => {
    for (const group of entities) {
      group.removeFromParent();
      disposeEntityMeshes(group);
    }
    entities.length = 0;
    dispose();
  };
  let timeout: ReturnType<typeof setTimeout> | undefined;
  try {
    const deadline = new Promise<never>((_, reject) => { timeout = setTimeout(() => reject(new Error('Renderer initialization or mesh generation timed out')), 90000); });
    await Promise.race([ready, deadline]);
    if (!instance.schematicManager) throw new Error('Renderer did not initialize its schematic manager');
    await instance.schematicManager.loadSchematic('machine', bytes);
    await Promise.race([meshesReady, deadline]);
    await Promise.race([addEntities(instance, entities), deadline]);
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
    // The library's tight bounds cover blocks only. Include mobile geometry in
    // the initial frame as well, including in the standalone thumbnail worker.
    if (entities.some(group => group.children.length > 0)) {
      const width = canvas.clientWidth, height = canvas.clientHeight;
      createViewerLayout(instance)(width, height, 0, 0, width, height);
    }
    if (interactive) {
      const controls = instance.cameraManager.controls.get(instance.cameraManager.activeControlKey);
      controls.minPolarAngle = 0; controls.maxPolarAngle = Math.PI;
      controls.enablePan = false;
      controls.update();
      instance.setBackgroundColor(backgroundColor);
    } else {
      instance.sceneManager.scene.background = null;
      instance.renderManager.renderer.setClearColor(0, 0);
    }
    instance.invalidate();
    await new Promise<void>(accept => requestAnimationFrame(() => requestAnimationFrame(() => accept())));
    instance.renderManager?.render();
    return instance;
  } catch (error) {
    clearTimeout(timeout); instance.dispose(); throw error;
  }
}
