package ua.uzh.taplab;

import java.nio.ByteBuffer;
import java.util.Arrays;
import java.util.Locale;
import javax.crypto.Cipher;
import static ua.uzh.taplab.Wire.*;

/** TapLab 2: only the safe assigns permissions. A credential identifies one enrollment. */
final class Access {
    static final int OPEN=1, CLOSE=2, STATUS=3, INVITE=4, VIEWER=5;
    static final class Token {
        final String id; final byte[] key;
        Token(String s){
            String v=s.replaceAll("\\s","").toUpperCase(Locale.ROOT);
            if(!v.matches("TL2:[0-9A-F]{8}:[0-9A-F]{64}"))
                throw new IllegalArgumentException("Потрібен код TL2 з ID та ключем, який видав власник сейфа.");
            id=v.substring(4,12);key=hex(v.substring(13));
            if(Arrays.equals(key,new byte[32]))throw new IllegalArgumentException("Нульовий ключ дозволено лише в лабораторії.");
        }
    }
    static final int TIMER_GET=0x40, MAX_TICKS=20, DEFAULT_TICKS=4;
    static boolean timer(int cmd){return cmd>=TIMER_GET&&cmd<=TIMER_GET+MAX_TICKS;}
    static String durationRest(int ticks){
        int tenths=Math.max(100,ticks*25);
        return (tenths/10)+(tenths%10==0?"":",5");
    }
    static String duration(int ticks){
        if(ticks<1||ticks>MAX_TICKS)throw new IllegalArgumentException("Недопустимий час");
        return (ticks/10)+","+(ticks%10)+" с";
    }
    static String title(int cmd){
        if(cmd==TIMER_GET)return "Зчитати час відкриття";
        if(timer(cmd))return "Зберегти час "+duration(cmd-TIMER_GET);
        switch(cmd){case OPEN:return "Подати імпульс на замок";case CLOSE:return "Вимкнути вихід замка";case STATUS:return "Перевірити стан";case INVITE:return "Дозволити керування";case VIEWER:return "Дозволити перегляд";default:throw new IllegalArgumentException();}
    }
    static String state(int n){
        if(n>=8&&n<64&&(n&8)!=0){
            String output=(n&4)!=0?"MOSFET":"RELAY";
            if((n&2)!=0)return output+" · Імпульс завершено\nГеркон "+((n>>5)&1)+" → "+((n>>4)&1)+" → "+(n&1)+"\nДо · під час · після";
            return output+" · Вихід вимкнено"+"\nГеркон "+((n&1)!=0?"1 · контакт розімкнено":"0 · контакт замкнено");
        }
        if(n==0)return "Онови стан через NFC";
        if(n>=1&&n<=7)return "Старий профіль · прив’яжи D7 заново";
        throw new IllegalArgumentException();
    }
    static byte[] seal(byte[] k,int id,long n,int cmd,byte[] challenge,byte[] text)throws Exception{
        if(n<=0||k.length!=32||challenge.length!=16)throw new IllegalArgumentException();
        if(text==null)title(cmd);
        else if(cmd!=0||text.length<1||text.length>LIMIT)throw new IllegalArgumentException();
        byte[] iv=random(12);iv[0]&=127;
        byte[] h=ByteBuffer.allocate(25).put((byte)(text==null?8:3)).putInt(id).putLong(n).put(iv).array();
        return join(h,gcm(Cipher.ENCRYPT_MODE,k,iv,join(h,challenge),text==null?new byte[]{(byte)cmd}:text));
    }
    static byte[] checkEcho(byte[] key,byte[] packet,byte[] challenge,byte[] received,byte[] text)throws Exception{
        byte[] iv=Arrays.copyOfRange(packet,13,25);iv[0]|=0x80;
        byte[] result=gcm(Cipher.DECRYPT_MODE,key,iv,join(packet,challenge),received);
        if(!Arrays.equals(text,result))throw new SecurityException();
        return result;
    }
    static byte[] verify(byte[] k,byte[] packet,byte[] challenge,byte[] sealed,int cmd,Rounds rounds)throws Exception{
        if(sealed.length!=30||!rounds.ready())throw new SecurityException();
        byte[] iv=Arrays.copyOfRange(packet,13,25);iv[0]|=0x80;
        byte[] r=gcm(Cipher.DECRYPT_MODE,k,iv,join(join(packet,challenge),rounds.previous),sealed);
        rounds.checkReport(r,cmd);
        if(r[0]!=cmd||r[1]<0||r[1]>3)throw new SecurityException();
        if(timer(cmd)){
            if(r[1]==0){
                if(r[2]<1||r[2]>MAX_TICKS||(cmd!=TIMER_GET&&cmd-TIMER_GET!=r[2]))
                    throw new SecurityException();
            }else if(r[1]==2||r[2]!=0)throw new SecurityException();
            return r;
        }
        if(r[1]==0||r[1]==2){
            if(r[2]<8||r[2]>=64||(r[2]&8)==0||((r[2]&2)==0&&r[2]>15)||((r[2]&2)!=0)!=(cmd==OPEN&&r[1]==0)||
               (r[1]==2&&cmd!=OPEN))throw new SecurityException();
        }else if(r[2]!=0)throw new SecurityException();
        state(r[2]);
        return r;
    }
}
