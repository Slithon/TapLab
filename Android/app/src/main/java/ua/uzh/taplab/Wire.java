package ua.uzh.taplab;

import java.nio.ByteBuffer;
import java.util.Arrays;
import java.io.ByteArrayOutputStream;
import java.security.SecureRandom;
import javax.crypto.Cipher;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;

final class Wire {
    static final int LIMIT=256, STEP=8;
    static final byte[] SELECT=hex("00 A4 04 00 07 F0 01 02 03 04 05 06");
    static final SecureRandom RND=new SecureRandom();
    static byte[] random(int size){byte[] b=new byte[size];RND.nextBytes(b);return b;}
    static String hex(byte[] b){
        StringBuilder sb=new StringBuilder(b.length*2);
        String digits="0123456789ABCDEF";
        for(byte x:b)sb.append(digits.charAt((x&255)>>>4)).append(digits.charAt(x&15));
        return sb.toString();
    }
    static byte[] hex(String text){
        String s=text.replaceAll("\\s+","");
        if(!s.matches("(?:[a-fA-F0-9]{2})*"))throw new IllegalArgumentException("HEX потребує пар цифр 00…FF");
        byte[] b=new byte[s.length()/2];
        for(int i=0;i<b.length;i++)b[i]=(byte)Integer.parseInt(s.substring(i*2,i*2+2),16);
        return b;
    }
    static byte[] join(byte[] a,byte[] b){
        byte[] r=Arrays.copyOf(a,a.length+b.length);
        System.arraycopy(b,0,r,a.length,b.length);return r;
    }
    static byte[] gcm(int mode,byte[] key,byte[] iv,byte[] aad,byte[] data)throws Exception{
        Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
        c.init(mode,new SecretKeySpec(key,"AES"),new GCMParameterSpec(128,iv));
        c.updateAAD(aad);
        return c.doFinal(data);
    }
    static byte[] pack(byte[] key,int id,long count,byte[] msg)throws Exception{
        if(msg.length<1||msg.length>LIMIT)throw new IllegalArgumentException("Введи від 1 до 256 байтів");
        if(key==null)return msg.clone();
        if(count<1||key.length!=32)throw new IllegalArgumentException("Ключ або лічильник");
        byte[] iv=random(12);iv[0]&=0x7f;
        byte[] head=ByteBuffer.allocate(25).put((byte)1).putInt(id).putLong(count).put(iv).array();
        return join(head,gcm(Cipher.ENCRYPT_MODE,key,iv,head,msg));
    }
    static byte[] open(byte[] key,byte[] packet)throws Exception{
        if(key==null)return packet.clone();
        if(packet.length<42||packet.length>297||packet[0]!=1||packet[13]<0)throw new SecurityException();
        return gcm(Cipher.DECRYPT_MODE,key,Arrays.copyOfRange(packet,13,25),
            Arrays.copyOf(packet,25),Arrays.copyOfRange(packet,25,packet.length));
    }
    // The receiver must issue only one reply per accepted, unique request.
    static byte[] reply(int mode,byte[] key,byte[] packet,byte[] data)throws Exception{
        if(key==null)return data.clone();
        byte[] iv=Arrays.copyOfRange(packet,13,25);iv[0]|=0x80;
        return gcm(mode,key,iv,packet,data);
    }
    static byte[] sw(int code){return new byte[]{(byte)(code>>8),(byte)code};}
    static byte[] ok(byte[] b){return join(b,sw(0x9000));}
    static boolean select(byte[] b){
        return Arrays.equals(b,SELECT)||Arrays.equals(b,join(SELECT,new byte[1]));
    }
    static final class Session{
        final byte[] key;
        byte[] packet;
        String credential;
        byte[] text;
        Session(byte[] k,String id,long count,byte[] msg){
            this(k,new byte[41+msg.length]);credential=id;counter=count;text=msg.clone();
        }
        int command, challengeSize;
        long counter;
        final byte[] challenge=new byte[16];
        Session(byte[] k,String credential,long counter,int command){
            this(k,new byte[42]);
            this.credential=credential;this.counter=counter;this.command=command;
        }
        final ByteArrayOutputStream rx=new ByteArrayOutputStream();
        int offset;
        boolean started,done,enrolling;
        byte[] answer;
        Session(byte[] k,byte[] p){key=k==null?null:k.clone();packet=p.clone();}
        Enrollment pair;
        Rounds rounds;
        String report="";
        private byte[] abort(){done=true;return sw(0x6982);}
        void destroy(){if(rounds!=null)rounds.destroy();if(pair!=null)pair.destroy();if(enrolling)Arrays.fill(packet,(byte)0);if(key!=null)Arrays.fill(key,(byte)0);if(text!=null)Arrays.fill(text,(byte)0);done=true;}
        byte[] run(byte[] b){
            if(done||b==null)return sw(0x6985);
            if(enrolling){try{return pair.run(this,b);}catch(Exception e){done=true;answer=null;return sw(0x6982);}}
            if(select(b)){
                if(started)return sw(0x6985);
                started=true;
                return ok(new byte[]{(byte)(command!=0?8:text!=null?3:key==null?0:1),(byte)(packet.length>>8),(byte)packet.length});
            }
            if(!started)return sw(0x6985);
            if(b.length<4||b[0]!=(byte)0x80)return sw(0x6d00);
            int off=(b[2]&255)*256+(b[3]&255);
            if((command!=0||text!=null)&&challengeSize<16){
                if(b[1]!=(byte)0xc2||b.length!=13||off!=challengeSize||b[4]!=8)return sw(0x6985);
                System.arraycopy(b,5,challenge,off,8);
                challengeSize+=8;
                if(challengeSize==16){
                    try{packet=Access.seal(key,(int)Long.parseLong(credential,16),counter,command,challenge,text);if(command!=0)rounds=new Rounds(key,challenge,packet);}
                    catch(Exception e){done=true;return sw(0x6f00);}
                }
                return sw(0x9000);
            }
            if(b[1]==(byte)0xca){
                if(b.length!=5)return sw(0x6700);
                int n=b[4]&255;
                if(off!=offset||n<1||n>STEP||off+n>packet.length)return sw(0x6b00);
                offset+=n;return ok(Arrays.copyOfRange(packet,off,offset));
            }
            if(offset!=packet.length)return sw(0x6985);
            if(command!=0){
                if(b[1]==(byte)0xd6||b[1]==(byte)0xd7){
                    if(rx.size()!=0)return abort();
                    try{return rounds.next(b);}catch(Exception e){return abort();}
                }
                if(!rounds.ready()||(b[1]!=(byte)0xda&&b[1]!=(byte)0xe0))return abort();
            }
            if(b[1]==(byte)0xda){
                if(b.length<6||b.length>5+STEP||b.length!=5+(b[4]&255))return sw(0x6700);
                if(off!=rx.size()||off+b.length-5>(command!=0?30:LIMIT+(key==null?0:16)))return sw(0x6b00);
                rx.write(b,5,b.length-5);return sw(0x9000);
            }
            if(b[1]==(byte)0xe0&&off==0&&b.length==4){
                done=true;
                try{
                    if(command!=0){
                        byte[] verified=Access.verify(key,packet,challenge,rx.toByteArray(),command,rounds);
                        report=Rounds.describe(verified);answer=Arrays.copyOf(verified,3);
                    }else answer=text!=null?Access.checkEcho(key,packet,challenge,rx.toByteArray(),text):
                        reply(Cipher.DECRYPT_MODE,key,packet,rx.toByteArray());
                    return sw(0x9000);
                }
                catch(Exception e){return sw(0x6982);}
            }
            return sw(0x6d00);
        }
    }
}
