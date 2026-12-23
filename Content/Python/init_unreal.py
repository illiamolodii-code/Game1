"""Runs when the editor starts. Imports textures and builds materials that are missing or older than ash_materials.VERSION."""
import unreal

_handle = None


def _tick(_dt):
    if unreal.AssetRegistryHelpers.get_asset_registry().is_loading_assets():
        return
    unreal.unregister_slate_post_tick_callback(_handle)
    import ash_materials
    ash_materials.build()


if "-game" not in unreal.SystemLibrary.get_command_line().lower():  # editor only
    _handle = unreal.register_slate_post_tick_callback(_tick)
