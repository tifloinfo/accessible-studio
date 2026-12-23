// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Tiflo.Info

// Native Sign in with ChatGPT support for the open-source token-sharing flow.
// Secrets are protected with Windows DPAPI and never exposed to the browser.

enum class OpenAIAuthKind {ApiKey,ChatGPTPlan};

struct OpenAICredential {
    OpenAIAuthKind kind{OpenAIAuthKind::ApiKey};
    std::string secret;
    QString model, account;
    QJsonArray history;
    OpenAICredential()=default;
    OpenAICredential(const OpenAICredential&)=delete;
    OpenAICredential& operator=(const OpenAICredential&)=delete;
    OpenAICredential(OpenAICredential &&other) noexcept:kind(other.kind),secret(std::move(other.secret)),model(std::move(other.model)),account(std::move(other.account)),history(std::move(other.history)){}
    OpenAICredential& operator=(OpenAICredential &&other) noexcept{if(this!=&other){EraseString(secret);kind=other.kind;secret=std::move(other.secret);model=std::move(other.model);account=std::move(other.account);history=std::move(other.history);}return *this;}
    ~OpenAICredential(){EraseString(secret);}
    bool chatGPTPlan() const{return kind==OpenAIAuthKind::ChatGPTPlan;}
};

struct ChatGPTModel {QString slug,displayName;};
struct ChatGPTProfile {
    QString clientId,subject,email,name,accessToken,refreshToken,idToken,scope,selectedModel;
    qint64 expiresAt{};
    std::vector<ChatGPTModel> models;
    bool connected() const{return !clientId.isEmpty()&&!subject.isEmpty()&&!accessToken.isEmpty()&&!refreshToken.isEmpty()&&scope.split(u' ',Qt::SkipEmptyParts).contains(QStringLiteral("chatgpt.tokens.use.direct"));}
};
struct ChatGPTStore {QString hostId;std::vector<ChatGPTProfile> profiles;int active{-1};bool preferPlan{}, unreadable{};};
struct ChatGPTIdentity {QString subject,email,name;};
struct OpenAIHttpResult {DWORD status{};QByteArray body;bool received{};};

static std::mutex chatGPTAuthMutex;
static std::vector<ChatGPTProfile> pendingRotations;

struct AuthOperation {
    std::mutex mutex;
    HINTERNET request{};
    std::atomic_bool cancelled{false};
    void cancel(){
        std::lock_guard<std::mutex> lock(mutex);
        cancelled=true;
        CloseTrackedNetworkRequest(request);
        request=nullptr;
    }
};
static thread_local AuthOperation *authOperation{};
template<class Work> static bool RunAuthOperation(Work work){
    AuthOperation operation;
    QProgressDialog progress(QApplication::activeWindow());
    progress.setWindowTitle(QStringLiteral("Accessible Studio"));
    progress.setLabelText(QString::fromWCharArray(Tr(UiText::SettingsTitle)));
    progress.setRange(0,0);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    std::atomic_bool done{false};
    bool result=false;
    std::thread worker([&]{
        authOperation=&operation;
        result=work();
        authOperation=nullptr;
        done=true;
    });
    QEventLoop loop;
    QTimer poll;
    auto deadline=GetTickCount64()+300000;
    QObject::connect(&poll,&QTimer::timeout,[&]{
        if(done){loop.quit();return;}
        if(shuttingDown||GetTickCount64()>=deadline||progress.wasCanceled())operation.cancel();
    });
    poll.start(50);
    loop.exec();
    worker.join();
    return result;
}

static QString ChatGPTAuthPath(){
    QString root=qEnvironmentVariable("APPDATA");
    if(root.isEmpty())root=QDir::homePath()+QStringLiteral("/AppData/Roaming");
    return QDir(root).filePath(QStringLiteral("obs-studio/plugin_config/accessible-studio/chatgpt-auth.dat"));
}

static QByteArray Base64UrlDecode(QByteArray value){value.replace('-','+');value.replace('_','/');while(value.size()%4)value.append('=');return QByteArray::fromBase64(value);}
static QByteArray Base64UrlEncode(const QByteArray &value){return value.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);}
static QByteArray RandomUrlValue(int bytes){QByteArray value(bytes,Qt::Uninitialized);auto *rng=QRandomGenerator::system();for(int i=0;i<bytes;i+=4){quint32 word=rng->generate();int count=std::min(4,bytes-i);memcpy(value.data()+i,&word,static_cast<size_t>(count));}return Base64UrlEncode(value);}

static QJsonObject ProfileToJson(const ChatGPTProfile &profile){
    QJsonArray models;for(const auto &model:profile.models)models.append(QJsonObject{{QStringLiteral("slug"),model.slug},{QStringLiteral("display_name"),model.displayName}});
    return {{QStringLiteral("client_id"),profile.clientId},{QStringLiteral("subject"),profile.subject},{QStringLiteral("email"),profile.email},{QStringLiteral("name"),profile.name},{QStringLiteral("access_token"),profile.accessToken},{QStringLiteral("refresh_token"),profile.refreshToken},{QStringLiteral("id_token"),profile.idToken},{QStringLiteral("scope"),profile.scope},{QStringLiteral("selected_model"),profile.selectedModel},{QStringLiteral("expires_at"),profile.expiresAt},{QStringLiteral("models"),models}};
}
static ChatGPTProfile ProfileFromJson(const QJsonObject &object){
    ChatGPTProfile profile;profile.clientId=object.value(QStringLiteral("client_id")).toString();profile.subject=object.value(QStringLiteral("subject")).toString();profile.email=object.value(QStringLiteral("email")).toString();profile.name=object.value(QStringLiteral("name")).toString();profile.accessToken=object.value(QStringLiteral("access_token")).toString();profile.refreshToken=object.value(QStringLiteral("refresh_token")).toString();profile.idToken=object.value(QStringLiteral("id_token")).toString();profile.scope=object.value(QStringLiteral("scope")).toString();profile.selectedModel=object.value(QStringLiteral("selected_model")).toString();profile.expiresAt=object.value(QStringLiteral("expires_at")).toInteger();for(const QJsonValue &value:object.value(QStringLiteral("models")).toArray()){QJsonObject model=value.toObject();QString slug=model.value(QStringLiteral("slug")).toString();if(!slug.isEmpty())profile.models.push_back({slug,model.value(QStringLiteral("display_name")).toString(slug)});}return profile;
}
static QJsonObject StoreToJson(const ChatGPTStore &store){QJsonArray profiles;for(const auto &profile:store.profiles)profiles.append(ProfileToJson(profile));return {{QStringLiteral("version"),1},{QStringLiteral("host_id"),store.hostId},{QStringLiteral("active"),store.active},{QStringLiteral("prefer_plan"),store.preferPlan},{QStringLiteral("profiles"),profiles}};}

static bool SaveChatGPTStore(const ChatGPTStore &store){
    if(store.unreadable)return false;
    QByteArray plain=QJsonDocument(StoreToJson(store)).toJson(QJsonDocument::Compact);DATA_BLOB input{static_cast<DWORD>(plain.size()),reinterpret_cast<BYTE*>(plain.data())},output{};bool protectedOk=CryptProtectData(&input,L"Accessible Studio ChatGPT authentication",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output)!=FALSE;if(!plain.isEmpty())SecureZeroMemory(plain.data(),static_cast<size_t>(plain.size()));if(!protectedOk)return false;
    QString path=ChatGPTAuthPath();QDir().mkpath(QFileInfo(path).absolutePath());QSaveFile file(path);bool ok=file.open(QIODevice::WriteOnly)&&file.write(reinterpret_cast<const char*>(output.pbData),static_cast<qint64>(output.cbData))==static_cast<qint64>(output.cbData)&&file.commit();SecureZeroMemory(output.pbData,output.cbData);LocalFree(output.pbData);if(ok)QFile::setPermissions(path,QFileDevice::ReadOwner|QFileDevice::WriteOwner);return ok;
}

static ChatGPTStore LoadChatGPTStore(){
    ChatGPTStore store;QFile file(ChatGPTAuthPath());if(file.open(QIODevice::ReadOnly)){QByteArray encrypted=file.readAll();DATA_BLOB input{static_cast<DWORD>(encrypted.size()),reinterpret_cast<BYTE*>(encrypted.data())},output{};if(!encrypted.isEmpty()&&CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output)){QByteArray plain(reinterpret_cast<const char*>(output.pbData),static_cast<qsizetype>(output.cbData));QJsonObject object=QJsonDocument::fromJson(plain).object();store.hostId=object.value(QStringLiteral("host_id")).toString();store.active=object.value(QStringLiteral("active")).toInt(-1);store.preferPlan=object.value(QStringLiteral("prefer_plan")).toBool();for(const QJsonValue &value:object.value(QStringLiteral("profiles")).toArray())store.profiles.push_back(ProfileFromJson(value.toObject()));if(!plain.isEmpty())SecureZeroMemory(plain.data(),static_cast<size_t>(plain.size()));SecureZeroMemory(output.pbData,output.cbData);LocalFree(output.pbData);}if(!encrypted.isEmpty())SecureZeroMemory(encrypted.data(),static_cast<size_t>(encrypted.size()));}
    store.unreadable=file.exists()&&store.hostId.isEmpty();if(store.hostId.isEmpty())store.hostId=QStringLiteral("urn:uuid:")+QUuid::createUuid().toString(QUuid::WithoutBraces);if(store.active<0||store.active>=static_cast<int>(store.profiles.size()))store.active=store.profiles.empty()?-1:0;return store;
}

static QByteArray FormBody(const std::vector<std::pair<QString,QString>> &fields){QByteArray result;for(const auto &field:fields){if(!result.isEmpty())result.append('&');result.append(QUrl::toPercentEncoding(field.first));result.append('=');result.append(QUrl::toPercentEncoding(field.second));}return result;}

static OpenAIHttpResult OpenAIHttp(const wchar_t *host,const wchar_t *method,const wchar_t *path,const wchar_t *headers,const QByteArray &body,int receiveTimeout=45000){
    OpenAIHttpResult result;if(authOperation&&authOperation->cancelled)return result;HINTERNET session=WinHttpOpen(L"Accessible Studio/2.1.0-beta.1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);if(!session)return result;WinHttpSetTimeouts(session,15000,15000,30000,receiveTimeout);HINTERNET connection=WinHttpConnect(session,host,INTERNET_DEFAULT_HTTPS_PORT,0);HINTERNET request=connection?WinHttpOpenRequest(connection,method,path,nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE):nullptr;DisableRequestRedirects(request);TrackNetworkRequest(request);if(authOperation){std::lock_guard<std::mutex> lock(authOperation->mutex);if(authOperation->cancelled){CloseTrackedNetworkRequest(request);request=nullptr;}authOperation->request=request;}DWORD headerLength=headers?static_cast<DWORD>(-1L):0;BOOL sent=request?WinHttpSendRequest(request,headers,headerLength,body.isEmpty()?WINHTTP_NO_REQUEST_DATA:const_cast<char*>(body.constData()),static_cast<DWORD>(body.size()),static_cast<DWORD>(body.size()),0):FALSE;BOOL received=sent?WinHttpReceiveResponse(request,nullptr):FALSE;result.received=received!=FALSE;DWORD size=sizeof(result.status);if(received)WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&result.status,&size,WINHTTP_NO_HEADER_INDEX);constexpr qsizetype limit=16*1024*1024;if(received){for(;;){DWORD available=0;if(!WinHttpQueryDataAvailable(request,&available)){result.received=false;break;}if(!available)break;if(static_cast<quint64>(result.body.size())+available>static_cast<quint64>(limit)){result.received=false;break;}qsizetype offset=result.body.size();result.body.resize(offset+static_cast<qsizetype>(available));DWORD read=0;if(!WinHttpReadData(request,result.body.data()+offset,available,&read)){result.body.resize(offset);result.received=false;break;}result.body.resize(offset+static_cast<qsizetype>(read));}}if(authOperation){std::lock_guard<std::mutex> lock(authOperation->mutex);CloseTrackedNetworkRequest(authOperation->request);authOperation->request=nullptr;}else CloseTrackedNetworkRequest(request);if(connection)WinHttpCloseHandle(connection);WinHttpCloseHandle(session);return result;
}

static bool VerifyRs256(const QByteArray &signingInput,const QByteArray &signature,const QJsonObject &jwk){
    QByteArray modulus=Base64UrlDecode(jwk.value(QStringLiteral("n")).toString().toLatin1()),exponent=Base64UrlDecode(jwk.value(QStringLiteral("e")).toString().toLatin1());if(modulus.isEmpty()||exponent.isEmpty())return false;BCRYPT_RSAKEY_BLOB header{};header.Magic=BCRYPT_RSAPUBLIC_MAGIC;header.BitLength=static_cast<ULONG>(modulus.size()*8);header.cbPublicExp=static_cast<ULONG>(exponent.size());header.cbModulus=static_cast<ULONG>(modulus.size());QByteArray blob(static_cast<qsizetype>(sizeof(header))+exponent.size()+modulus.size(),Qt::Uninitialized);memcpy(blob.data(),&header,sizeof(header));memcpy(blob.data()+sizeof(header),exponent.constData(),static_cast<size_t>(exponent.size()));memcpy(blob.data()+sizeof(header)+exponent.size(),modulus.constData(),static_cast<size_t>(modulus.size()));BCRYPT_ALG_HANDLE algorithm{};BCRYPT_KEY_HANDLE key{};NTSTATUS opened=BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_RSA_ALGORITHM,nullptr,0);NTSTATUS imported=opened>=0?BCryptImportKeyPair(algorithm,nullptr,BCRYPT_RSAPUBLIC_BLOB,&key,reinterpret_cast<PUCHAR>(blob.data()),static_cast<ULONG>(blob.size()),0):opened;QByteArray hash=QCryptographicHash::hash(signingInput,QCryptographicHash::Sha256);BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};NTSTATUS verified=imported>=0?BCryptVerifySignature(key,&padding,reinterpret_cast<PUCHAR>(hash.data()),static_cast<ULONG>(hash.size()),reinterpret_cast<PUCHAR>(const_cast<char*>(signature.constData())),static_cast<ULONG>(signature.size()),BCRYPT_PAD_PKCS1):imported;if(key)BCryptDestroyKey(key);if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);return verified>=0;
}

static bool ValidateOpenAIIdToken(const QString &token,const QString &clientId,const QString &nonce,ChatGPTIdentity &identity,QString &error){
    QList<QByteArray> parts=token.toLatin1().split('.');if(parts.size()!=3){error=AuthText("OpenAI returned an invalid identity token.");return false;}QJsonObject header=QJsonDocument::fromJson(Base64UrlDecode(parts[0])).object(),claims=QJsonDocument::fromJson(Base64UrlDecode(parts[1])).object();QString kid=header.value(QStringLiteral("kid")).toString();if(header.value(QStringLiteral("alg")).toString()!=QStringLiteral("RS256")||kid.isEmpty()){error=AuthText("OpenAI returned an unsupported identity signature.");return false;}
    qint64 now=QDateTime::currentSecsSinceEpoch();bool audienceOk=claims.value(QStringLiteral("aud")).toString()==clientId;if(claims.value(QStringLiteral("aud")).isArray())for(const QJsonValue &value:claims.value(QStringLiteral("aud")).toArray())audienceOk|=value.toString()==clientId;identity.subject=claims.value(QStringLiteral("sub")).toString();identity.email=claims.value(QStringLiteral("email")).toString();identity.name=claims.value(QStringLiteral("name")).toString();if(claims.value(QStringLiteral("iss")).toString()!=QStringLiteral("https://auth.openai.com")||!audienceOk||!claims.value(QStringLiteral("exp")).isDouble()||!claims.value(QStringLiteral("iat")).isDouble()||claims.value(QStringLiteral("exp")).toInteger()<=now-5||claims.value(QStringLiteral("iat")).toInteger()>now+300||claims.value(QStringLiteral("nonce")).toString()!=nonce||identity.subject.isEmpty()){error=AuthText("OpenAI identity validation failed.");return false;}
    OpenAIHttpResult jwks=OpenAIHttp(L"auth.openai.com",L"GET",L"/.well-known/jwks.json",nullptr,{});QJsonArray keys=QJsonDocument::fromJson(jwks.body).object().value(QStringLiteral("keys")).toArray();QJsonObject selected;for(const QJsonValue &value:keys){QJsonObject key=value.toObject();if(key.value(QStringLiteral("kid")).toString()==kid&&key.value(QStringLiteral("kty")).toString()==QStringLiteral("RSA")){selected=key;break;}}if(!jwks.received||jwks.status!=200||selected.isEmpty()||!VerifyRs256(parts[0]+'.'+parts[1],Base64UrlDecode(parts[2]),selected)){error=AuthText("OpenAI identity signature validation failed.");return false;}return true;
}

static bool UpdateChatGPTModels(ChatGPTProfile &profile){
    SecureWideText headers=AuthorizationHeader(profile.accessToken.toStdString(),false);OpenAIHttpResult result=OpenAIHttp(L"api.openai.com",L"GET",L"/v1/models",headers.value.c_str(),{});if(!result.received||result.status<200||result.status>=300)return false;std::vector<ChatGPTModel> models;for(const QJsonValue &value:QJsonDocument::fromJson(result.body).object().value(QStringLiteral("models")).toArray()){QJsonObject object=value.toObject();if(object.value(QStringLiteral("visibility")).toString()!=QStringLiteral("list"))continue;QString slug=object.value(QStringLiteral("slug")).toString();if(!slug.isEmpty())models.push_back({slug,object.value(QStringLiteral("display_name")).toString(slug)});}if(models.empty())return false;profile.models=std::move(models);auto available=[&](const QString &slug){return std::any_of(profile.models.begin(),profile.models.end(),[&](const ChatGPTModel &model){return model.slug==slug;});};if(!available(profile.selectedModel)){for(const QString &preferred:{QStringLiteral("gpt-5.4-mini"),QStringLiteral("gpt-6.1-sol")})if(available(preferred)){profile.selectedModel=preferred;break;}if(profile.selectedModel.isEmpty()||!available(profile.selectedModel))profile.selectedModel=profile.models.front().slug;}return true;
}

static QString OAuthErrorText(const QJsonObject &object,const QString &fallback){QString text=object.value(QStringLiteral("error_description")).toString();if(text.isEmpty())text=object.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();if(text.isEmpty())text=object.value(QStringLiteral("detail")).toString();return text.isEmpty()?fallback:text;}

static bool RefreshChatGPTProfile(ChatGPTStore &store,int index,QString &error){
    if(index<0||index>=static_cast<int>(store.profiles.size()))return false;ChatGPTProfile &profile=store.profiles[static_cast<size_t>(index)];auto pending=std::find_if(pendingRotations.begin(),pendingRotations.end(),[&](const ChatGPTProfile &candidate){return candidate.clientId==profile.clientId&&candidate.subject==profile.subject;});
    if(pending!=pendingRotations.end()){
        profile.accessToken=pending->accessToken;profile.refreshToken=pending->refreshToken;profile.expiresAt=pending->expiresAt;profile.scope=pending->scope;
        if(!SaveChatGPTStore(store)){error=AuthText("Windows could not save the ChatGPT connection.");return false;}
        pendingRotations.erase(pending);
        if(profile.expiresAt>QDateTime::currentSecsSinceEpoch()+300)return true;
    }
    QByteArray body=FormBody({{QStringLiteral("grant_type"),QStringLiteral("refresh_token")},{QStringLiteral("client_id"),profile.clientId},{QStringLiteral("refresh_token"),profile.refreshToken},{QStringLiteral("resource"),QStringLiteral("https://api.openai.com/v1")}});OpenAIHttpResult result=OpenAIHttp(L"auth.openai.com",L"POST",L"/api/accounts/oauth/token",L"Content-Type: application/x-www-form-urlencoded\r\n",body);QJsonObject object=QJsonDocument::fromJson(result.body).object();if(!result.received||result.status!=200){error=OAuthErrorText(object,AuthText("The ChatGPT connection could not be renewed. Sign in again."));return false;}QString access=object.value(QStringLiteral("access_token")).toString(),refresh=object.value(QStringLiteral("refresh_token")).toString(),scope=object.value(QStringLiteral("scope")).toString(profile.scope);if(access.isEmpty()||refresh.isEmpty()||!scope.split(u' ',Qt::SkipEmptyParts).contains(QStringLiteral("chatgpt.tokens.use.direct"))){error=AuthText("ChatGPT plan usage is not enabled for this connection.");return false;}profile.accessToken=access;profile.refreshToken=refresh;profile.scope=scope;profile.expiresAt=QDateTime::currentSecsSinceEpoch()+object.value(QStringLiteral("expires_in")).toInteger(3600);if(SaveChatGPTStore(store))return true;pendingRotations.push_back(profile);error=AuthText("Windows could not save the ChatGPT connection.");return false;
}

struct OAuthCallback {QString code,state,clientId,error;};
static OAuthCallback WaitForOAuthCallback(SOCKET listener,const QString &state){
    auto end=GetTickCount64()+300000;
    do{
    OAuthCallback callback;bool ready=false;for(;GetTickCount64()<end&&!ready&&!shuttingDown&&!(authOperation&&authOperation->cancelled);){fd_set reads;FD_ZERO(&reads);FD_SET(listener,&reads);timeval timeout{1,0};int selected=select(0,&reads,nullptr,nullptr,&timeout);if(selected<0){callback.error=AuthText("The local sign-in callback failed.");return callback;}ready=selected>0;}if(!ready){callback.error=shuttingDown?AuthText("ChatGPT sign-in stopped because Accessible Studio is closing."):AuthText("ChatGPT sign-in timed out.");return callback;}SOCKET client=accept(listener,nullptr,nullptr);if(client!=INVALID_SOCKET){DWORD timeout=1500;setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));}if(client==INVALID_SOCKET){callback.error=AuthText("The local sign-in callback failed.");return callback;}QByteArray request;char buffer[2048];auto deadline=GetTickCount64()+5000;while(GetTickCount64()<deadline&&request.size()<32768&&!request.contains("\r\n\r\n")){int count=recv(client,buffer,sizeof(buffer),0);if(count<=0)break;request.append(buffer,count);}QByteArray first=request.left(request.indexOf("\r\n"));QList<QByteArray> words=first.split(' ');if(words.size()>=2){QUrl url=QUrl::fromEncoded(words[1]);if(url.path()==QStringLiteral("/auth/callback")){QUrlQuery query(url);callback.code=query.queryItemValue(QStringLiteral("code"));callback.state=query.queryItemValue(QStringLiteral("state"));callback.clientId=query.queryItemValue(QStringLiteral("client_id"));callback.error=query.queryItemValue(QStringLiteral("error"));}}QString heading=callback.error.isEmpty()?AuthText("Return to Accessible Studio"):AuthText("Sign-in was not completed");
QString instruction=callback.error.isEmpty()?AuthText("You may close this browser tab and return to OBS Studio."):AuthText("Return to OBS Studio for details.");
QByteArray html=QStringLiteral("<!doctype html><meta charset=utf-8><title>Accessible Studio</title><h1>%1</h1><p>%2</p>").arg(heading.toHtmlEscaped(),instruction.toHtmlEscaped()).toUtf8();QByteArray response="HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: "+QByteArray::number(html.size())+"\r\n\r\n"+html;send(client,response.constData(),static_cast<int>(response.size()),0);closesocket(client);if(callback.state!=state)continue;if(callback.code.isEmpty()&&callback.error.isEmpty())callback.error=AuthText("OpenAI returned an incomplete sign-in response.");return callback;
    }while(GetTickCount64()<end&&!shuttingDown&&!(authOperation&&authOperation->cancelled));
    OAuthCallback stopped;stopped.error=AuthText("ChatGPT sign-in timed out.");return stopped;
}

static bool SignInWithChatGPT(bool addAccount,QString &error){
    WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data)!=0){error=AuthText("Windows could not start the local sign-in listener.");return false;}SOCKET listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);address.sin_port=0;bool listening=listener!=INVALID_SOCKET&&bind(listener,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0&&listen(listener,1)==0;int length=sizeof(address);if(listening)listening=getsockname(listener,reinterpret_cast<sockaddr*>(&address),&length)==0;if(!listening){if(listener!=INVALID_SOCKET)closesocket(listener);WSACleanup();error=AuthText("Windows could not open the local ChatGPT sign-in callback.");return false;}
    ChatGPTStore store;{std::lock_guard<std::mutex> lock(chatGPTAuthMutex);store=LoadChatGPTStore();if(!SaveChatGPTStore(store)){closesocket(listener);WSACleanup();error=AuthText("Accessible Studio could not protect the ChatGPT connection on this computer.");return false;}}
    bool returning=!addAccount&&store.active>=0&&store.active<static_cast<int>(store.profiles.size());ChatGPTProfile prior;if(returning)prior=store.profiles[static_cast<size_t>(store.active)];QString state=QString::fromLatin1(RandomUrlValue(32)),nonce=QString::fromLatin1(RandomUrlValue(32)),verifier=QString::fromLatin1(RandomUrlValue(48));QString challenge=QString::fromLatin1(Base64UrlEncode(QCryptographicHash::hash(verifier.toLatin1(),QCryptographicHash::Sha256)));quint16 port=ntohs(address.sin_port);QString redirect=QStringLiteral("http://127.0.0.1:%1/auth/callback").arg(port);QUrl authorization(QStringLiteral("https://auth.openai.com/api/accounts/authorize"));QUrlQuery query;query.addQueryItem(QStringLiteral("client_id"),returning?prior.clientId:QStringLiteral("dynamic_agent_client"));if(!returning)query.addQueryItem(QStringLiteral("agent_name_hint"),QStringLiteral("Accessible Studio"));query.addQueryItem(QStringLiteral("ext_agent_host_id"),store.hostId);if(returning&&!prior.idToken.isEmpty())query.addQueryItem(QStringLiteral("id_token_hint"),prior.idToken);if(returning&&!prior.email.isEmpty())query.addQueryItem(QStringLiteral("login_hint"),prior.email);query.addQueryItem(QStringLiteral("response_type"),QStringLiteral("code"));query.addQueryItem(QStringLiteral("redirect_uri"),redirect);query.addQueryItem(QStringLiteral("scope"),QStringLiteral("openid profile email offline_access resource.invoke chatgpt.tokens.use.direct"));query.addQueryItem(QStringLiteral("resource"),QStringLiteral("https://api.openai.com/v1"));query.addQueryItem(QStringLiteral("state"),state);query.addQueryItem(QStringLiteral("nonce"),nonce);query.addQueryItem(QStringLiteral("code_challenge_method"),QStringLiteral("S256"));query.addQueryItem(QStringLiteral("code_challenge"),challenge);authorization.setQuery(query);if(!QDesktopServices::openUrl(authorization)){closesocket(listener);WSACleanup();error=AuthText("Accessible Studio could not open the ChatGPT sign-in page.");return false;}
    OAuthCallback callback=WaitForOAuthCallback(listener,state);closesocket(listener);WSACleanup();if(!callback.error.isEmpty()&&callback.state.isEmpty()){error=callback.error;return false;}if(callback.state!=state){error=AuthText("ChatGPT sign-in returned an invalid security state.");return false;}if(!callback.error.isEmpty()){error=callback.error==QStringLiteral("access_denied")?AuthText("ChatGPT sign-in was cancelled or plan usage was not authorized."):callback.error;return false;}QString clientId=returning?prior.clientId:callback.clientId;if(clientId.isEmpty()||clientId==QStringLiteral("dynamic_agent_client")||(returning&&!callback.clientId.isEmpty()&&callback.clientId!=clientId)){error=AuthText("OpenAI did not return the expected app registration.");return false;}int profileIndex=returning?store.active:static_cast<int>(store.profiles.size());

    QByteArray tokenBody=FormBody({{QStringLiteral("grant_type"),QStringLiteral("authorization_code")},{QStringLiteral("client_id"),clientId},{QStringLiteral("code"),callback.code},{QStringLiteral("code_verifier"),verifier},{QStringLiteral("redirect_uri"),redirect},{QStringLiteral("resource"),QStringLiteral("https://api.openai.com/v1")}});OpenAIHttpResult tokenResult=OpenAIHttp(L"auth.openai.com",L"POST",L"/api/accounts/oauth/token",L"Content-Type: application/x-www-form-urlencoded\r\n",tokenBody);QJsonObject token=QJsonDocument::fromJson(tokenResult.body).object();if(!tokenResult.received||tokenResult.status!=200){error=OAuthErrorText(token,AuthText("OpenAI could not complete ChatGPT sign-in."));return false;}QString access=token.value(QStringLiteral("access_token")).toString(),refresh=token.value(QStringLiteral("refresh_token")).toString(),idToken=token.value(QStringLiteral("id_token")).toString(),scope=token.value(QStringLiteral("scope")).toString();if(access.isEmpty()||refresh.isEmpty()||idToken.isEmpty()||!scope.split(u' ',Qt::SkipEmptyParts).contains(QStringLiteral("chatgpt.tokens.use.direct"))){error=AuthText("ChatGPT plan usage was not granted for this connection.");return false;}ChatGPTIdentity identity;if(!ValidateOpenAIIdToken(idToken,clientId,nonce,identity,error))return false;if(returning&&!prior.subject.isEmpty()&&identity.subject!=prior.subject){error=AuthText("The returned ChatGPT account does not match the selected connection.");return false;}
    ChatGPTProfile profile;profile.clientId=clientId;profile.subject=identity.subject;profile.email=identity.email;profile.name=identity.name;profile.accessToken=access;profile.refreshToken=refresh;profile.idToken=idToken;profile.scope=scope;profile.expiresAt=QDateTime::currentSecsSinceEpoch()+token.value(QStringLiteral("expires_in")).toInteger(3600);UpdateChatGPTModels(profile);if(profile.selectedModel.isEmpty()){error=AuthText("No eligible ChatGPT model was available for Accessible Studio.");return false;}if(returning)store.profiles[static_cast<size_t>(profileIndex)]=std::move(profile);else store.profiles.push_back(std::move(profile));store.active=profileIndex;store.preferPlan=true;{std::lock_guard<std::mutex> lock(chatGPTAuthMutex);if(!SaveChatGPTStore(store)){error=AuthText("Windows could not save the ChatGPT connection.");return false;}pendingRotations.erase(std::remove_if(pendingRotations.begin(),pendingRotations.end(),[&](const ChatGPTProfile &candidate){return candidate.clientId==clientId&&candidate.subject==identity.subject;}),pendingRotations.end());}return true;
}

static bool RevokeChatGPTProfile(QString &warning){
    std::lock_guard<std::mutex> lock(chatGPTAuthMutex);ChatGPTStore store=LoadChatGPTStore();if(store.active<0||store.active>=static_cast<int>(store.profiles.size()))return true;ChatGPTProfile &profile=store.profiles[static_cast<size_t>(store.active)];auto pending=std::find_if(pendingRotations.begin(),pendingRotations.end(),[&](const ChatGPTProfile &candidate){return candidate.clientId==profile.clientId&&candidate.subject==profile.subject;});if(pending!=pendingRotations.end()){profile.refreshToken=pending->refreshToken;pendingRotations.erase(pending);}bool confirmed=true;if(!profile.refreshToken.isEmpty()){OpenAIHttpResult discovery=OpenAIHttp(L"auth.openai.com",L"GET",L"/.well-known/openid-configuration",nullptr,{});QUrl endpoint(QJsonDocument::fromJson(discovery.body).object().value(QStringLiteral("revocation_endpoint")).toString());confirmed=discovery.received&&discovery.status==200&&endpoint.scheme()==QStringLiteral("https")&&endpoint.host()==QStringLiteral("auth.openai.com")&&!endpoint.path().isEmpty();if(confirmed){QByteArray body=FormBody({{QStringLiteral("token"),profile.refreshToken},{QStringLiteral("token_type_hint"),QStringLiteral("refresh_token")},{QStringLiteral("client_id"),profile.clientId}});std::wstring path=endpoint.path().toStdWString();OpenAIHttpResult result=OpenAIHttp(L"auth.openai.com",L"POST",path.c_str(),L"Content-Type: application/x-www-form-urlencoded\r\n",body);confirmed=result.received&&result.status==200;}}profile.accessToken.clear();profile.refreshToken.clear();profile.idToken.clear();profile.expiresAt=0;bool saved=SaveChatGPTStore(store);if(!confirmed)warning=AuthText("The local connection was cleared, but OpenAI did not confirm remote sign-out. You can disconnect Accessible Studio in ChatGPT Settings.");return saved;
}

static bool SelectChatGPTProfile(int index){std::lock_guard<std::mutex> lock(chatGPTAuthMutex);ChatGPTStore store=LoadChatGPTStore();if(index<0||index>=static_cast<int>(store.profiles.size()))return false;store.active=index;store.preferPlan=true;return SaveChatGPTStore(store);}
static bool SelectChatGPTModel(const QString &model){std::lock_guard<std::mutex> lock(chatGPTAuthMutex);ChatGPTStore store=LoadChatGPTStore();if(store.active<0||store.active>=static_cast<int>(store.profiles.size()))return false;auto &profile=store.profiles[static_cast<size_t>(store.active)];if(!std::any_of(profile.models.begin(),profile.models.end(),[&](const ChatGPTModel &item){return item.slug==model;}))return false;profile.selectedModel=model;return SaveChatGPTStore(store);}
static bool SetPreferChatGPTPlan(bool enabled){std::lock_guard<std::mutex> lock(chatGPTAuthMutex);ChatGPTStore store=LoadChatGPTStore();store.preferPlan=enabled;return SaveChatGPTStore(store);}

static QString ChatGPTProfileLabel(const ChatGPTProfile &profile){if(!profile.name.isEmpty()&&!profile.email.isEmpty())return profile.name+QStringLiteral(" — ")+profile.email;if(!profile.email.isEmpty())return profile.email;if(!profile.name.isEmpty())return profile.name;return AuthText("ChatGPT account");}

static bool AllowsApiKey(const ChatGPTStore &store){return !store.unreadable&&!store.preferPlan;}

static bool RequireOpenAICredential(OpenAICredential &credential){
    ChatGPTStore store=LoadChatGPTStore();
    if(!AllowsApiKey(store)){
        QString error=AuthText("The selected ChatGPT connection is unavailable.");
        if(!store.unreadable&&store.active>=0&&store.active<static_cast<int>(store.profiles.size())){
            ChatGPTProfile &profile=store.profiles[static_cast<size_t>(store.active)];
            bool ready=profile.connected();
            if(ready&&profile.expiresAt<=QDateTime::currentSecsSinceEpoch()+300){
                ready=RunAuthOperation([&]{
                    std::lock_guard<std::mutex> lock(chatGPTAuthMutex);
                    return RefreshChatGPTProfile(store,store.active,error);
                });
            }
            if(ready){
                credential.kind=OpenAIAuthKind::ChatGPTPlan;
                credential.secret=profile.accessToken.toStdString();
                credential.model=profile.selectedModel;
                credential.account=profile.clientId+u'/'+profile.subject;
                return true;
            }
        }
        QMessageBox::warning(obsMainWindow,QStringLiteral("Accessible Studio"),error);
        ShowSettings();
        return false;
    }
    std::string key;if(ReadApiKey(key)){credential.kind=OpenAIAuthKind::ApiKey;credential.account=QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromStdString(key),QCryptographicHash::Sha256).toHex());credential.secret=std::move(key);credential.model=QStringLiteral("gpt-5.4-mini");return true;}if(apiKeyPromptDeclined){QMessageBox::information(obsMainWindow,QStringLiteral("Accessible Studio"),AuthText("Connect a ChatGPT plan or save an OpenAI API key before using canvas analysis."));return false;}ShowSettings();return false;
}

static bool ParseChatGPTStream(const QByteArray &stream,QByteArray &completed,QString &error){
    QList<QByteArray> lines=stream.split('\n');for(QByteArray line:lines){line=line.trimmed();if(!line.startsWith("data:"))continue;QByteArray data=line.mid(5).trimmed();if(data=="[DONE]")continue;QJsonObject event=QJsonDocument::fromJson(data).object();QString type=event.value(QStringLiteral("type")).toString();if(type==QStringLiteral("response.completed")){QJsonObject response=event.value(QStringLiteral("response")).toObject();if(!response.isEmpty())completed=QJsonDocument(response).toJson(QJsonDocument::Compact);}else if(type==QStringLiteral("response.failed")||type==QStringLiteral("response.incomplete")||type==QStringLiteral("error")){QJsonObject response=event.value(QStringLiteral("response")).toObject();QJsonObject detail=response.value(QStringLiteral("error")).toObject();if(detail.isEmpty())detail=event.value(QStringLiteral("error")).toObject();QString code=detail.value(QStringLiteral("code")).toString();if(code==QStringLiteral("subscription_sharing_usage_limit_exceeded"))error=AuthText("The ChatGPT plan usage limit was reached. Open OpenAI Settings and choose Manage usage.");else if(code==QStringLiteral("subscription_sharing_user_not_eligible"))error=AuthText("ChatGPT plan usage is unavailable for this account or workspace. Choose another connection or use an API key.");else if(code==QStringLiteral("subscription_sharing_usage_unavailable"))error=AuthText("ChatGPT plan usage is temporarily unavailable. Try again later or use an API key.");else error=detail.value(QStringLiteral("message")).toString();if(error.isEmpty())error=code;if(error.isEmpty())error=AuthText("ChatGPT plan inference did not complete.");}}return !completed.isEmpty();
}
