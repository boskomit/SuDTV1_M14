package rs.m14.iptv

import android.content.ContentProviderOperation
import android.content.ContentUris
import android.content.ContentValues
import android.content.Context
import android.media.tv.TvContract

/**
 * Projects the validated snapshots into the TV Provider under this app's own input (TR-11).
 * Stable key = internal provider id (service id / occurrence id); no delete-all/reinsert;
 * only rows owned by this input are touched. Serialized by a lock.
 */
object ProviderProjector {
    private val lock = Any()

    fun channelIds(ctx: Context, inputId: String): Map<String, Long> {
        val out = HashMap<String, Long>()
        ctx.contentResolver.query(TvContract.buildChannelsUriForInput(inputId),
            arrayOf(TvContract.Channels._ID, TvContract.Channels.COLUMN_INTERNAL_PROVIDER_ID), null, null, null)?.use {
            while (it.moveToNext()) it.getString(1)?.let { id -> out[id] = it.getLong(0) }
        }
        return out
    }

    /** Reconcile channels with a valid complete catalogue; removed services are deleted. */
    fun syncChannels(ctx: Context, inputId: String, services: List<Service>): Map<String, Long> = synchronized(lock) {
        val existing = channelIds(ctx, inputId).toMutableMap()
        for (s in services) {
            val v = ContentValues().apply {
                put(TvContract.Channels.COLUMN_INPUT_ID, inputId)
                put(TvContract.Channels.COLUMN_TYPE, TvContract.Channels.TYPE_OTHER)
                put(TvContract.Channels.COLUMN_SERVICE_TYPE, TvContract.Channels.SERVICE_TYPE_AUDIO_VIDEO)
                put(TvContract.Channels.COLUMN_DISPLAY_NUMBER, s.number.toString())
                put(TvContract.Channels.COLUMN_DISPLAY_NAME, s.name)
                put(TvContract.Channels.COLUMN_INTERNAL_PROVIDER_ID, s.id)
            }
            val id = existing[s.id]
            if (id != null) ctx.contentResolver.update(TvContract.buildChannelUri(id), v, null, null)
            else ctx.contentResolver.insert(TvContract.Channels.CONTENT_URI, v)?.let { existing[s.id] = ContentUris.parseId(it) }
        }
        val keep = services.map { it.id }.toSet()
        for ((sid, rowId) in existing.toMap()) if (sid !in keep) { ctx.contentResolver.delete(TvContract.buildChannelUri(rowId), null, null); existing.remove(sid) }
        existing
    }

    /** Programme rows keyed by occurrence id (stored in internal provider data). */
    fun syncPrograms(ctx: Context, channelId: Long, epg: Epg) = synchronized(lock) {
        val have = HashMap<String, Long>()
        ctx.contentResolver.query(TvContract.buildProgramsUriForChannel(channelId),
            arrayOf(TvContract.Programs._ID, TvContract.Programs.COLUMN_INTERNAL_PROVIDER_DATA), null, null, null)?.use {
            while (it.moveToNext()) it.getBlob(1)?.let { b -> have[String(b)] = it.getLong(0) }
        }
        val want = epg.programmes.associateBy { it.occurrenceId }
        val ops = ArrayList<ContentProviderOperation>()
        for ((occ, rowId) in have) if (occ !in want) ops.add(ContentProviderOperation.newDelete(TvContract.buildProgramUri(rowId)).build())
        for (p in epg.programmes) if (p.occurrenceId !in have) {
            ops.add(ContentProviderOperation.newInsert(TvContract.Programs.CONTENT_URI)
                .withValue(TvContract.Programs.COLUMN_CHANNEL_ID, channelId)
                .withValue(TvContract.Programs.COLUMN_TITLE, p.title)
                .withValue(TvContract.Programs.COLUMN_START_TIME_UTC_MILLIS, p.startUtcMs)
                .withValue(TvContract.Programs.COLUMN_END_TIME_UTC_MILLIS, p.endUtcMs)
                .withValue(TvContract.Programs.COLUMN_INTERNAL_PROVIDER_DATA, p.occurrenceId.toByteArray())
                .build())
        }
        ops.chunked(300).forEach { ctx.contentResolver.applyBatch(TvContract.AUTHORITY, ArrayList(it)) }
        android.util.Log.i("Projector", "programs ch=$channelId +${ops.count { true }} ops (have=${have.size}, want=${want.size})")
    }

    fun serviceIdOf(ctx: Context, channelUri: android.net.Uri): String? =
        ctx.contentResolver.query(channelUri, arrayOf(TvContract.Channels.COLUMN_INTERNAL_PROVIDER_ID), null, null, null)?.use {
            if (it.moveToFirst()) it.getString(0) else null
        }
}
