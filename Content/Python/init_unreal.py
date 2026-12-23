"""Runs when the editor starts. Creates the game's materials once, if they are missing."""
import unreal

_handle = None


def _tick(_dt):
    if unreal.AssetRegistryHelpers.get_asset_registry().is_loading_assets():
        return
    unreal.unregister_slate_post_tick_callback(_handle)
    import ash_materials
    ash_materials.build()


_handle = unreal.register_slate_post_tick_callback(_tick)
