export interface MovementMode { x: number; y: number; z: number; cycle_gt: number; transformation_mask: number }
export interface Author { id: number; dc_username: string; dc_name: string | null; mc_uuid: string | null; mc_name: string | null; avatar_url: string | null }
export interface ExportCapability { mc_version: string; data_version: number; format: string; url: string }
export interface Machine {
  id: number; name: string; original_filename: string; original_format: string; original_sha256: string;
  source_data_version: number | null; creation_date: number | null; source_url: string | null;
  authors: Author[]; size_x: number; size_y: number; size_z: number; block_count: number;
  block_palette: { block: string; count: number }[]; movement_modes: MovementMode[];
  thumbnail_url: string; viewer_url: string; original_url: string; exports: ExportCapability[]; simulation_version: string;
}
export interface Catalog { schema_version: number; machines: Machine[] }
