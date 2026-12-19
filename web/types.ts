export interface MovementMode {
  x: number; y: number; z: number; cycle_gt: number | string; transformation_mask: number;
  pinhole_size?: number | null; minimal_push_limit?: number | null;
}
export interface Designer {
  id: number;
  youtube_name: string | null;
  dc_name: string | null;
  mc_name: string | null;
  youtube_username: string | null;
  dc_username: string | null;
  dc_user_id: string | null;
  mc_uuid: string | null;
  avatar_url: string | null;
}
export interface ExportCapability { mc_version: string; data_version: number; format: string; url: string }
export type StartingStep = { tick: number; pos: [number, number, number] } & (
  { action: 'update' } | { action: 'power'; duration: number } | { action: 'activate'; pulse: boolean }
);
export interface McjeRelease {
  id: string; name: string; release_date: string; release_order: number;
}
export interface VersionCheck extends EngineResult {
  status: 'completed' | 'inconclusive' | 'unsupported' | 'unavailable';
}
export interface VersionChecks { max_ticks: number; engines: Record<string, VersionCheck> }
export interface Machine {
  id: number; name: string; original_filename: string; original_format: string; original_sha256: string;
  catalog_filename: string;
  source_data_version: number | null; creation_date: number | null; source_url: string | null;
  description?: string;
  optimized?: boolean;
  assumed_min_mcje_version_id?: string | null;
  version_checks?: VersionChecks | null;
  starting_sequence?: StartingStep[][];
  designers: Designer[]; size_x: number; size_y: number; size_z: number; block_count: number;
  entity_count?: number | null;
  build_cost?: number | null;
  block_palette: { block: string; count: number }[]; movement_modes: MovementMode[];
  direction_count: number; movement_mode_count: number;
  minimal_push_limit?: number | null;
  thumbnail_url: string; viewer_url: string; original_url: string; exports: ExportCapability[];
  /** Per stat id (Catalog.stats): labels of the engines that confirm this machine's value; the other engines of the stat failed to. */
  verified: Record<string, string[]>;
  /** What each engine (by label) measured for this machine. */
  engine_results: Record<string, EngineResult>;
}
/** A verified stat and the engines that compute it (every engine for a cross-engine stat, one source for a static one). */
/** What an engine can simulate (model.json next to its code, plus its label). */
export interface EngineModel {
  id: string; label: string; name: string; game_version: string; game_version_id: string; summary: string;
  properties: Record<string, string>; blocks: string[]; limits: string[];
  features: { id: string; name: string; support: 'full' | 'partial' | 'none'; note: string }[];
}
/** What one engine measured for a machine: its moving cycles and why some activations failed. */
export interface EngineResult {
  modes: { x: number; y: number; z: number; cycle_gt: number; minimal_push_limit: number; pinhole_size: number }[];
  errors: string[];
}
export interface StatInfo { id: string; label: string; engines: string[] }
export interface TimelineEvent {
  title: string; occurred_at: number; date_precision: 'day' | 'minute' | 'second';
  description: string | null; source_url: string | null;
}
export interface OpenProblem { id: number; solved: boolean; difficulty: number }
export interface Catalog { schema_version: number; machines: Machine[]; designers: Designer[]; stats: StatInfo[]; models: EngineModel[]; mcje_versions: McjeRelease[]; timeline_events?: TimelineEvent[]; open_problems?: OpenProblem[] }
