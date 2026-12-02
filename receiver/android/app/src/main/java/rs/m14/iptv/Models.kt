package rs.m14.iptv

import org.json.JSONObject

// Read-only views of data that the C++ core already validated (schema, invariants, freshness). No policy here.
data class Variant(val id: String, val label: String, val rtspUri: String)
data class Service(val id: String, val number: Int, val name: String, val variants: List<Variant>)
data class Catalogue(val revision: String, val instance: String, val epochUtcMs: Long, val services: List<Service>)
data class Programme(val occurrenceId: String, val title: String, val startUtcMs: Long, val endUtcMs: Long)
data class Epg(val serviceId: String, val instance: String, val coverageStartUtcMs: Long, val coverageEndUtcMs: Long, val programmes: List<Programme>)

object Models {
    fun catalogue(json: String): Catalogue {
        val j = JSONObject(json)
        val a = j.getJSONArray("services")
        val svcs = (0 until a.length()).map { i ->
            val s = a.getJSONObject(i); val v = s.getJSONArray("variants")
            Service(s.getString("id"), s.getInt("number"), s.getString("name"),
                (0 until v.length()).map { k -> v.getJSONObject(k).let { Variant(it.getString("id"), it.getString("label"), it.getString("rtspUri")) } })
        }
        return Catalogue(j.getString("revision"), j.getString("instance"), j.getLong("epochUtcMs"), svcs)
    }

    fun epg(serviceId: String, json: String): Epg {
        val j = JSONObject(json); val a = j.getJSONArray("programmes")
        return Epg(serviceId, j.getString("instance"), j.getLong("coverageStartUtcMs"), j.getLong("coverageEndUtcMs"),
            (0 until a.length()).map { i -> a.getJSONObject(i).let { Programme(it.getString("occurrenceId"), it.getString("title"), it.getLong("startUtcMs"), it.getLong("endUtcMs")) } })
    }
}
