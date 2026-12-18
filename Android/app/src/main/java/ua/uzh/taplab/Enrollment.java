package ua.uzh.taplab;

import java.security.*;
import java.security.spec.X509EncodedKeySpec;
import java.util.Arrays;
import java.util.Locale;
import java.nio.ByteBuffer;
import javax.crypto.KeyAgreement;
import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;
import static ua.uzh.taplab.Wire.*;

/** D7, one commitment per foreground session. Pairing never operates the lock. */
final class Enrollment {
    private static final byte[] PREFIX=hex("302A300506032B656E032100");
    private static final int[] INS={0,0xca,0xc2,0xcb,0xcc,0xd1,0,0xda};
    private final byte[][] parts=new byte[8][];
    private KeyPair keys;
    private int stage,at;
    private String digits;
    String sas;
    boolean saveRequested,confirmed;
    final String name;
    byte[] key;
    private static void require(boolean ok){if(!ok)throw new SecurityException();}
    private static byte[] hash(byte[] msg)throws Exception{
        return MessageDigest.getInstance("SHA-256").digest(msg);
    }
    private static byte[] mac(byte[] key,byte[] msg)throws Exception{
        Mac h=Mac.getInstance("HmacSHA256");
        h.init(new SecretKeySpec(key,"HmacSHA256"));return h.doFinal(msg);
    }
    private static byte[] expand(byte[] prk,char label)throws Exception{
        return mac(prk,new byte[]{'T','L','7',(byte)label,1});
    }
    private static void wipe(byte[] b){if(b!=null)Arrays.fill(b,(byte)0);}
    static Session create(String name,String id)throws Exception{
        require(id.matches("[0-9A-Fa-f]{8}")&&!id.equals("00000000"));
        Session s=new Session(null,new byte[32]);
        s.credential=id;s.enrolling=true;s.pair=new Enrollment(name,id);return s;
    }
    private Enrollment(String title,String id)throws Exception{
        name=title;
        keys=KeyPairGenerator.getInstance("XDH").generateKeyPair();
        byte[] encoded=keys.getPublic().getEncoded();
        require(encoded.length==44&&Arrays.equals(PREFIX,Arrays.copyOf(encoded,12)));
        parts[3]=join(join(hex(id),Arrays.copyOfRange(encoded,12,44)),random(16));
        parts[1]=hash(join(hex("544C3743"),parts[3]));
        parts[2]=new byte[50];parts[5]=new byte[16];parts[7]=new byte[17];
    }
    private byte[] expected;
    private void derive()throws Exception{
        byte[] hello=parts[2],pub=Arrays.copyOf(hello,32);
        require((hello[48]==7||hello[48]==4||hello[48]==15)&&(hello[49]==1||hello[49]==2));
        require(pub[31]>=0);
        int i=30;
        while(i>0&&pub[i]==-1)i--;
        require(pub[31]!=127||i>0||(pub[0]&255)<237);
        PublicKey peer=KeyFactory.getInstance("XDH").generatePublic(new X509EncodedKeySpec(join(PREFIX,pub)));
        KeyAgreement dh=KeyAgreement.getInstance("XDH");
        dh.init(keys.getPrivate());dh.doPhase(peer,true);
        byte[] shared=dh.generateSecret(),prk=null;
        try{
            require(shared.length==32&&!MessageDigest.isEqual(shared,new byte[32]));
            prk=mac(hash(join(hex("544C3750"),join(parts[3],hello))),shared);
            key=expand(prk,'K');
            long number=ByteBuffer.wrap(expand(prk,'S')).getInt()&0xffffffffL;
            digits=String.format(Locale.ROOT,"%06d",number%1000000L);
            parts[4]=Arrays.copyOf(expand(prk,'P'),16);
            expected=Arrays.copyOf(expand(prk,'B'),16);
        }finally{wipe(shared);wipe(prk);keys=null;}
    }
    int rights(){return parts[2][48];}
    String role(){return (rights()==4?"Лише стан":rights()==15?"Власник":"Керування")+" · "+(parts[2][49]==1?"RELAY":"MOSFET");}
    byte[] run(Session s,byte[] b)throws Exception{
        if(stage==0){
            require(select(b));stage++;s.started=true;
            return ok(new byte[]{9,0,32});
        }
        require(b.length>=4&&b[0]==(byte)0x80);
        int ins=b[1]&255,offset=(b[2]&255)*256+(b[3]&255);
        if(stage==6||stage==8){
            require(offset==0&&b.length==4);
            if(stage==8){require(ins==0xe0);s.done=true;}
            else if(ins==0xf2){saveRequested=confirmed=true;stage++;}
            else require(ins==0xf1);
            return sw(0x9000);
        }
        require(ins==INS[stage]&&offset==at&&b.length>=5);
        byte[] buf=parts[stage];
        int n=b[4]&255;
        boolean read=stage==1||stage==3||stage==4;
        require(n==Math.min(STEP,buf.length-at)&&b.length==(read?5:5+n));
        if(!read)System.arraycopy(b,5,buf,at,n);
        byte[] result=read?ok(Arrays.copyOfRange(buf,at,at+n)):sw(0x9000);
        at+=n;
        if(at==buf.length){
            if(stage==2)derive();
            if(stage==5){require(MessageDigest.isEqual(expected,buf));sas=digits;}
            if(stage==7){
                byte state=buf[0];
                require((state&0xfe)==(parts[2][49]==2?12:8));
                byte[] tag=mac(key,new byte[]{'T','L','7',state});
                require(MessageDigest.isEqual(Arrays.copyOf(tag,16),Arrays.copyOfRange(buf,1,17)));
                s.answer=new byte[]{state};
            }
            at=0;stage++;
        }
        return result;
    }
    void destroy(){
        keys=null;sas=digits=null;wipe(key);wipe(expected);
        for(byte[] b:parts)wipe(b);
    }
}
