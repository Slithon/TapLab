package ua.uzh.taplab;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyProperties;
import android.security.keystore.KeyGenParameterSpec;
import java.security.KeyStore;
import java.util.*;
import javax.crypto.*;
import javax.crypto.spec.GCMParameterSpec;
import static ua.uzh.taplab.Wire.*;

final class Vault {
    final SharedPreferences prefs;
    Vault(Context ctx){ prefs=ctx.getSharedPreferences("profiles",Context.MODE_PRIVATE); }
    ArrayList<String> ids(){return new ArrayList<>(new TreeSet<>(prefs.getStringSet("ids",Collections.emptySet())));}
    String name(String id){return prefs.getString("name"+id,"");}
    long count(String id){return prefs.getLong("n"+id,0);}
    void commit(SharedPreferences.Editor e){
        if(!e.commit())throw new IllegalStateException("Помилка запису сховища");
    }
    long reserve(String id){
        long n=Math.addExact(count(id),1);
        commit(prefs.edit().putLong("n"+id,n));return n;
    }
    private SecretKey wrapping(boolean create)throws Exception{
        String alias="taplab.wrap.v1";
        KeyStore ks=KeyStore.getInstance("AndroidKeyStore");ks.load(null);
        if(ks.containsAlias(alias))return (SecretKey)ks.getKey(alias,null);
        if(!create)throw new IllegalStateException("Ключ сховища недоступний");
        KeyGenerator g=KeyGenerator.getInstance("AES","AndroidKeyStore");
        g.init(new KeyGenParameterSpec.Builder(alias,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
            .setKeySize(256).setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setUnlockedDeviceRequired(true).build());
        return g.generateKey();
    }
    void add(String name,String id,byte[] key)throws Exception{add(name,id,key,0);}
    int role(String id){return prefs.getInt("role"+id,0);}
    void add(String name,String id,byte[] key,int role)throws Exception{
        if(name.isEmpty()||name.length()>32||id.length()!=8||key.length!=32)
            throw new IllegalArgumentException("Перевір назву та код прив’язки");
        Set<String> ids=new HashSet<>(ids());
        if(!ids.add(id))throw new IllegalArgumentException("Цей код уже додано. Вибери сейф у списку.");
        Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.ENCRYPT_MODE,wrapping(true));c.updateAAD(hex(id));
        commit(prefs.edit().putStringSet("ids",ids).putString("name"+id,name)
            .putInt("role"+id,role).putString("key"+id,hex(join(c.getIV(),c.doFinal(key)))));
    }
    byte[] key(String id)throws Exception{
        byte[] blob=hex(prefs.getString("key"+id,""));
        Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.DECRYPT_MODE,wrapping(false),new GCMParameterSpec(128,blob,0,12));
        c.updateAAD(hex(id));return c.doFinal(blob,12,blob.length-12);
    }
    int durationTicks(String id){return prefs.getInt("duration"+id,0);}
    void recordDuration(String id,int ticks){
        if(!ids().contains(id)||ticks<1||ticks>Access.MAX_TICKS)throw new IllegalArgumentException();
        commit(prefs.edit().putInt("duration"+id,ticks));
    }
    void record(String id,int state){
        if(!ids().contains(id))throw new IllegalStateException();
        commit(prefs.edit().putInt("state"+id,state).putLong("time"+id,System.currentTimeMillis()));
    }
    boolean verified(String id){return prefs.contains("time"+id);}
    void delete(String id){
        Set<String> ids=new HashSet<>(ids());ids.remove(id);
        commit(prefs.edit().putStringSet("ids",ids).remove("name"+id).remove("key"+id).remove("state"+id).remove("time"+id).remove("role"+id).remove("duration"+id));
    }
}
