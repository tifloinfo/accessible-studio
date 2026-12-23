// SPDX-License-Identifier: GPL-2.0-or-later
static void TestRuntimeRegressions(){
    Check(CappedMeterReduction(15.0,12.1)==12.1,"Rounded meter reduction exceeds maximum");
    Check(CappedMeterReduction(1.1,12.1)==1.5,"Meter rounding below maximum changed");

    auto previous=api;
    static QMap<QString,QByteArray> values;
    values.clear();
    values.insert("existing","original");
    api.config_get_string=[](config*,const char*,const char *key)->const char*{
        auto it=values.constFind(QString::fromLatin1(key));
        return it==values.cend()?nullptr:it.value().constData();
    };
    api.config_has_user_value=[](config*,const char*,const char *key){return values.contains(QString::fromLatin1(key));};
    api.config_set_string=[](config*,const char*,const char *key,const char *value){values[QString::fromLatin1(key)]=value;};
    api.config_remove_value=[](config*,const char*,const char *key){return values.remove(QString::fromLatin1(key))>0;};
    api.config_save_safe=[](config*,const char*,const char*){return -1;};
    SettingsSnapshot before(nullptr);
    before.capture("General","existing");
    before.capture("General","missing");
    values["existing"]="changed";
    values["missing"]="new";
    Check(!before.restore(),"Settings rollback hid a persistence failure");
    Check(values.value("existing")=="original"&&!values.contains("missing"),"Settings rollback did not restore original values and absence");
    auto appdata=qgetenv("APPDATA");
    qunsetenv("APPDATA");
    bool ignored=RememberInputIgnored("microphone","type","signal","fingerprint");
    if(!appdata.isNull())qputenv("APPDATA",appdata);
    Check(!ignored&&!InputIgnored("microphone","type","signal","fingerprint"),"Failed stop-list save continued suppressing warnings");

    static int wanted,replacement;
    static void *removed;
    removed=nullptr;
    api.enum_sources=[](bool(*callback)(void*,void*),void *context){callback(context,fakeSource);};
    api.source_uuid=[](const void*){return "source";};
    api.source_get_ref=[](void *source){return source;};
    api.source_release=[](void*){};
    api.enum_filters=[](void *source,void(*callback)(void*,void*,void*),void *context){
        callback(source,&replacement,context);
        callback(source,&wanted,context);
    };
    api.source_settings=[](const void *filter){return reinterpret_cast<obs_data*>(const_cast<void*>(filter));};
    api.data_get_bool=[](obs_data*,const char*){return true;};
    api.data_get_string=[](obs_data *filter,const char*){return static_cast<void*>(filter)==&wanted?"original":"replacement";};
    api.data_release=[](obs_data*){};
    api.source_filter_remove=[](void*,void *filter){removed=filter;};
    SoundDoctor::RemoveApplied(R"([{"uuid":"source","operation":"original"}])");
    Check(removed==&wanted,"Sound Doctor undo removed the replacement filter");
    removed=nullptr;
    SoundDoctor::RemoveApplied(R"([{"uuid":"source","operation":"missing"}])");
    Check(!removed,"Sound Doctor undo removed an unrelated managed filter");
    api=previous;
}
