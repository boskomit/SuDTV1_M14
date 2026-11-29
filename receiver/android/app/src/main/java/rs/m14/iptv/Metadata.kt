package rs.m14.iptv

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL

data class Variant(val id: String, val label: String, val rtspUri: String)
data class Service(val id: String, val number: Int, val name: String, val variants: List<Variant>)
data class Catalogue(val revision: String, val instance: String, val epochUtcMs: Long, val services: List<Service>, val raw: String)
data class Programme(val occurrenceId: String, val title: String, val startUtcMs: Long, val endUtcMs: Long)
data class Epg(val serviceId: String, val instance: String, val coverageStart: Long, val coverageEnd: Long, val generatedAt: Long, val programmes: List<Programme>, val raw: String)

class MetadataException(msg: String) : Exception(msg)

/** REST client and validator for the v1 contract. Total deadline 5 s per attempt (NFR-08). */
object MetadataClient {
    private const val DEADLINE_MS = 5000

    fun get(url: String): String {
        val t0 = System.currentTimeMillis()
        val c = URL(url).openConnection() as HttpURLConnection
        c.connectTimeout = 2500; c.readTimeout = 2500
        try {
            if (c.responseCode != 200) throw MetadataException("HTTP ${c.responseCode}")
            val body = c.inputStream.bufferedReader().readText()
            if (System.currentTimeMillis() - t0 > DEADLINE_MS) throw MetadataException("deadline")
            return body
        } finally { c.disconnect() }
    }

    fun parseCatalogue(raw: String): Catalogue {
        val j = JSONObject(raw)
        if (j.getInt("schemaVersion") != 1 || !j.getBoolean("complete")) throw MetadataException("incomplete or unsupported catalogue")
        val arr = j.getJSONArray("services")
        val ids = HashSet<String>(); val nums = HashSet<Int>()
        val out = ArrayList<Service>()
        for (i in 0 until arr.length()) {
            val s = arr.getJSONObject(i)
            val id = s.getString("id"); val n = s.getInt("number")
            if (n < 1 || !ids.add(id) || !nums.add(n)) throw MetadataException("duplicate id/number")
            val va = s.getJSONArray("variants")
            if (va.length() != 2) throw MetadataException("need exactly two variants")
            val vs = (0 until 2).map { k -> va.getJSONObject(k).let { Variant(it.getString("id"), it.getString("label"), it.getString("rtspUri")) } }
            if (vs.map { it.id }.toSet() != setOf("high", "low")) throw MetadataException("variants must be high and low")
            out.add(Service(id, n, s.getString("name"), vs))
        }
        return Catalogue(j.getString("revision"), j.getString("broadcastInstanceId"), j.getLong("epochUtcMs"), out.sortedBy { it.number }, raw)
    }

    fun parseEpg(serviceId: String, raw: String): Epg {
        val j = JSONObject(raw)
        val a = j.getLong("coverageStartUtcMs"); val b = j.getLong("coverageEndUtcMs")
        if (b <= a) throw MetadataException("bad coverage")
        val arr = j.getJSONArray("programmes"); val out = ArrayList<Programme>()
        for (i in 0 until arr.length()) {
            val p = arr.getJSONObject(i)
            val s = p.getLong("startUtcMs"); val e = p.getLong("endUtcMs")
            if (e <= s) throw MetadataException("bad programme interval")
            out.add(Programme(p.getString("occurrenceId"), p.getString("title"), s, e))
        }
        return Epg(serviceId, j.getString("instance"), a, b, j.getLong("generatedAtUtcMs"), out, raw)
    }
}

/** Last-valid-snapshot cache + freshness policy (24 h catalogue, 6 h selected EPG; failures never refresh age). */
class MetadataRepository(private val ctx: Context) {
    private val dir get() = ctx.filesDir
    private val prefs get() = ctx.getSharedPreferences("m14meta", 0)
    companion object {
        const val CATALOGUE_MAX_AGE_MS = 24L * 3600 * 1000
        const val EPG_MAX_AGE_MS = 6L * 3600 * 1000
    }

    fun cachedCatalogue(): Catalogue? = try { MetadataClient.parseCatalogue(File(dir, "catalogue.json").readText()) } catch (_: Exception) { null }
    fun cachedEpg(serviceId: String): Epg? = try { MetadataClient.parseEpg(serviceId, File(dir, "epg_$serviceId.json").readText()) } catch (_: Exception) { null }
    fun catalogueAgeMs(): Long = System.currentTimeMillis() - prefs.getLong("catalogueAt", 0).let { if (it > System.currentTimeMillis()) 0 else it }
    fun epgAgeMs(serviceId: String): Long = System.currentTimeMillis() - prefs.getLong("epgAt_$serviceId", 0).let { if (it > System.currentTimeMillis()) 0 else it }
    fun catalogueStale() = catalogueAgeMs() > CATALOGUE_MAX_AGE_MS
    fun epgStale(serviceId: String) = cachedEpg(serviceId) == null || epgAgeMs(serviceId) > EPG_MAX_AGE_MS

    /** Fetch, validate, then atomically replace the cache. Returns null on failure (cache untouched). */
    fun refreshCatalogue(): Catalogue? = try {
        val raw = MetadataClient.get(Settings.metadataBase(ctx) + "/v1/services")
        val cat = MetadataClient.parseCatalogue(raw)
        val tmp = File(dir, "catalogue.json.tmp"); tmp.writeText(raw); tmp.renameTo(File(dir, "catalogue.json"))
        prefs.edit().putLong("catalogueAt", System.currentTimeMillis()).apply()
        cat
    } catch (e: Exception) { android.util.Log.w("Metadata", "catalogue refresh failed: ${e.message}"); null }

    fun refreshEpg(serviceId: String): Epg? = try {
        val raw = MetadataClient.get(Settings.metadataBase(ctx) + "/v1/services/$serviceId/epg")
        val epg = MetadataClient.parseEpg(serviceId, raw)
        val tmp = File(dir, "epg_$serviceId.json.tmp"); tmp.writeText(raw); tmp.renameTo(File(dir, "epg_$serviceId.json"))
        prefs.edit().putLong("epgAt_$serviceId", System.currentTimeMillis()).apply()
        epg
    } catch (e: Exception) { android.util.Log.w("Metadata", "epg refresh failed ($serviceId): ${e.message}"); null }
}
