/* PCM output is now handled by:
 * - SDK default (lisa_player_adapter.c) when no callback is set
 * - ACMF callback registered via app_player_init() when CONFIG_ACMF=y
 */
