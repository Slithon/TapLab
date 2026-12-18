package ua.uzh.taplab;

import android.nfc.cardemulation.HostApduService;
import android.os.Bundle;
import android.os.SystemClock;
import android.os.Handler;
import android.os.Looper;
import android.app.KeyguardManager;
import static ua.uzh.taplab.Wire.*;

public final class TapService extends HostApduService {
    static Session pending;
    static long until;
    static String notice="";
    static String trace="";
    static void stop(String reason){
        if(pending!=null)pending.destroy();
        pending=null;notice=reason;
    }
    static void arm(Session s){
        stop("Приклади телефон до зчитувача");
        int duration=s.enrolling?60000:30000;
        pending=s;until=SystemClock.elapsedRealtime()+duration;
        trace=s.enrolling||s.command!=0?"":s.text!=null?"AES-GCM · чекаю запит від плати":"TX · "+s.packet.length+" Б\n"+hex(s.packet);
        new Handler(Looper.getMainLooper()).postDelayed(()->{
            if(pending==s)stop(s.started?"Обмін розпочався, але час вичерпано. Перевір стан.":"Немає SELECT. Перевір екран плати й положення антени.");
        },duration);
    }
    static String describe(byte[] b){
        return "RX · "+b.length+" Б\n"+hex(b)+"\n"+new String(b,java.nio.charset.StandardCharsets.UTF_8).replaceAll("[\\p{Cntrl}&&[^\\n]]","·");
    }
    private Session writing;
    private void saveBeforeAck(Session s){
        writing=s;
        byte[] key=s.pair.key.clone();
        String id=s.credential,name=s.pair.name;
        int role=s.pair.rights();
        notice="Зберігаю ключ. Тримай телефон біля сейфа…";
        new Thread(()->{
            boolean success=false;
            try{
                Vault v=new Vault(getApplicationContext());
                v.add(name,id,key,role);
                byte[] stored=v.key(id);
                success=java.security.MessageDigest.isEqual(key,stored);
                java.util.Arrays.fill(stored,(byte)0);
            }catch(Exception ignored){
                success=false;
            }finally{java.util.Arrays.fill(key,(byte)0);}
            final boolean storedOk=success;
            new Handler(Looper.getMainLooper()).post(()->{
                if(writing!=s)return;
                writing=null;
                if(pending!=s)return;
                if(!storedOk||SystemClock.elapsedRealtime()>=until||getSystemService(KeyguardManager.class).isDeviceLocked()){
                    stop("Запис не підтверджено. Перевір стан перед повтором.");
                    sendResponseApdu(sw(0x6985));
                }else{
                    notice="Чекаю підтвердження сейфа…";
                    sendResponseApdu(sw(0x9000));
                }
            });
        },"D7-storage").start();
    }
    @Override public byte[] processCommandApdu(byte[] b,Bundle extras){
        Session s=pending;
        if(s==null)return sw(0x6985);
        if(SystemClock.elapsedRealtime()>=until||getSystemService(KeyguardManager.class).isDeviceLocked()){
            stop("Заблоковано або час вичерпано");return sw(0x6985);
        }
        if(writing==s)return sw(0x6985);
        byte[] result=s.run(b);
        if(s.enrolling&&s.pair.saveRequested&&!s.done){
            s.pair.saveRequested=false;
            saveBeforeAck(s);
            return null;
        }
        if(s.text!=null&&s.started){
            trace=s.challengeSize<16?"HCE · SELECT отримано. Запит "+s.challengeSize+" / 16 Б":
                "AES-GCM · TX "+s.offset+" / "+s.packet.length+" Б\n"+hex(s.packet)+"\nRX · "+s.rx.size()+" Б";
        }
        if(s.done){
            if(s.enrolling){
                if(s.answer==null)stop("Прив’язку не підтверджено. Якщо на LCD було SAVED, перевір стан.");
                else{
                    try{
                        new Vault(this).record(s.credential,s.answer[0]&255);
                        stop("Прив’язано · "+s.pair.role()+". Можна забрати телефон.");
                    }catch(Exception e){stop("Сейф підтвердив запис. Онови стан через NFC.");}
                }
            }else if(s.answer!=null&&s.command!=0){
                String msg;
                switch(s.answer[1]){
                    case 0:
                        try {
                            if(Access.timer(s.command)){
                                new Vault(this).recordDuration(s.credential,s.answer[2]);
                                msg=(s.command==Access.TIMER_GET?"На сейфі встановлено ":"Сейф зберіг ")+Access.duration(s.answer[2])+". Замок не вмикався.";
                                break;
                            }
                            new Vault(this).record(s.credential,s.answer[2]);
                            msg=s.command>=4?"Забери цей телефон. На D7 PAIR READY приклади новий і звір цифри.":"Відповідь сейфа · "+Access.state(s.answer[2]);
                        } catch(Exception e){msg="Відповідь перевірено. Не вдалося зберегти стан.";}
                        break;
                    case 1:msg="Сейф відмовив у доступі";break;
                    case 2:msg="Пауза після імпульсу. Дочекайся готовності на LCD.";break;
                    default:msg=Access.timer(s.command)?"Помилка таймера. Зчитай значення з сейфа.":"Помилка на платі. Перевір стан повторно.";
                }
                stop(msg+s.report);
            }else if(s.answer!=null){
                trace+="\n"+describe(s.answer);
                stop(s.key==null?"RAW · отримано неперевірену відповідь":"Відповідь перевірено");
            }else stop("Помилка автентичності відповіді");
        }else if(!s.enrolling||!s.pair.confirmed)notice=s.enrolling?"Тримай телефон біля сейфа…":s.command!=0?"Тримай телефон біля сейфа…":"Плата зчитала "+s.offset+" / "+s.packet.length+" Б";
        return result;
    }
    @Override public void onDeactivated(int reason){
        if(pending!=null&&pending.started)stop(Access.timer(pending.command)?
            "Немає підтвердження. Зчитай час із сейфа. Для цієї функції потрібна прошивка D7.":pending.enrolling?
            "Зв’язок перервано. Якщо бачиш SAVED, перевір стан з цим профілем. Інакше почни заново.":
            "Зв’язок перервано. Перевір механізм перед повтором.");
    }
}
