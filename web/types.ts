export interface MovementMode {
  x: number; y: number; z: number; cycle_gt: number; transformation_mask: number;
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
export const assumedMcjeVersions = ['Beta 1.7+', '1.5+', '1.8+', '1.11+', '1.12+', '1.13+', '1.15+'] as const;
export type AssumedMcjeVersionSupport = typeof assumedMcjeVersions[number];
export interface Machine {
  id: number; name: string; original_filename: string; original_format: string; original_sha256: string;
  source_data_version: number | null; creation_date: number | null; source_url: string | null;
  assumed_mcje_version_support?: AssumedMcjeVersionSupport | null;
  designers: Designer[]; size_x: number; size_y: number; size_z: number; block_count: number;
  block_palette: { block: string; count: number }[]; movement_modes: MovementMode[];
  direction_count: number; movement_mode_count: number;
  minimal_push_limit?: number | null;
  thumbnail_url: string; viewer_url: string; original_url: string; exports: ExportCapability[];
  /** Per stat id (Catalog.stats): labels of the engines that confirm this machine's value; the other engines of the stat failed to. */
  verified: Record<string, string[]>;
}
/** A verified stat and the engines that compute it (every engine for a cross-engine stat, one source for a static one). */
export interface StatInfo { id: string; label: string; engines: string[] }
export interface TimelineEvent {
  title: string; occurred_at: number; date_precision: 'day' | 'minute' | 'second';
  description: string | null; source_url: string | null;
}
export interface Catalog { schema_version: number; machines: Machine[]; designers: Designer[]; stats: StatInfo[]; timeline_events?: TimelineEvent[] }
