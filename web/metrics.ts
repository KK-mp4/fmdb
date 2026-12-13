import type { Machine, MovementMode } from './types';

const distance = (mode: MovementMode) => Math.abs(mode.x) + Math.abs(mode.y) + Math.abs(mode.z);
export const speed = (mode: MovementMode) => 20 * distance(mode) / Number(mode.cycle_gt);

export const fastestSpeed = (modes: MovementMode[]) => modes.length
  ? Math.max(...modes.map(speed))
  : null;

export const volume = (machine: Machine) => machine.size_x * machine.size_y * machine.size_z;

export function smallestPinhole(machine: Machine) {
  let smallest = Infinity;
  for (const mode of machine.movement_modes) {
    if (mode.pinhole_size != null) smallest = Math.min(smallest, mode.pinhole_size);
  }
  return Number.isFinite(smallest) ? smallest : null;
}

function compareModeSpeed(a: MovementMode, b: MovementMode) {
  const left = BigInt(distance(a)) * BigInt(b.cycle_gt);
  const right = BigInt(distance(b)) * BigInt(a.cycle_gt);
  return left < right ? -1 : left > right ? 1 : 0;
}

export function compareMachineSpeed(a: Machine, b: Machine, direction: 1 | -1) {
  const fastestMode = (machine: Machine) => machine.movement_modes.reduce<MovementMode | undefined>(
    (best, mode) => !best || compareModeSpeed(mode, best) > 0 ? mode : best, undefined,
  );
  const left = fastestMode(a);
  const right = fastestMode(b);
  if (!left || !right) return Number(!left) - Number(!right);
  return direction * compareModeSpeed(left, right);
}
