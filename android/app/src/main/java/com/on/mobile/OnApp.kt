package com.on.mobile

import android.app.Application
import com.on.mobile.on.OnNative

/** Deja el contexto disponible para el anuncio DNS-SD de las fuentes ON. */
class OnApp : Application() {
    override fun onCreate() {
        super.onCreate()
        OnNative.attach(this)
    }
}
