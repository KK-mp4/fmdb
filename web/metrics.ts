import type { Machine, MovementMode } from './types';

export const speed = (mode: MovementMode) => 20 * (Math.abs(mode.x) + Math.abs(mode.y) + Math.abs(mode.z)) / mode.cycle_gt;

export const fastestSpeed = (machine: Machine) => machine.movement_modes.length
  ? Math.max(...machine.movement_modes.map(speed))
  : null;
